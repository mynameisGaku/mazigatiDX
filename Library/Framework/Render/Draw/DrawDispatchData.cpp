// SPDX-License-Identifier: MIT
#include "DrawDispatchData.h"

#include "Library/Core/Memory/Memory.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/Render/Draw/DrawCommand.h"

namespace
{
	constexpr int32 FixedWords = static_cast<int32>( sizeof( FDrawDispatchData ) / 4 ); // 命令の固定部のワード数。
	constexpr int32 EntryWords = static_cast<int32>( sizeof( FDrawDispatchEntryData ) / 4 ); // 計算 1 回分の固定部のワード数。
	constexpr int32 HandleWords = 2; // 64 ビットの番号 1 つのワード数。
	constexpr int32 ViewWords = 4; // ミップ範囲つきの画像 1 つのワード数（番号 2 + 開始 + 段数）。

	static_assert( sizeof( FDrawDispatchData ) % 4 == 0 && sizeof( FDrawDispatchEntryData ) % 4 == 0, "dispatch command data must be made of 4-byte words" );
	static_assert( sizeof( FBufferResourceHandle ) == 8 && sizeof( FTextureResourceHandle ) == 8, "handles are written as two words" );

	// 64 ビットの値を 2 ワードで書く。
	void WriteU64( uint32* Out, uint64 Value )
	{
		FMemory::Memcpy( Out, &Value, sizeof( Value ) );
	}

	// 2 ワードから 64 ビットの値を読む。
	uint64 ReadU64( const uint32* In )
	{
		uint64 Value = 0;
		FMemory::Memcpy( &Value, In, sizeof( Value ) );
		return Value;
	}

	bool IsValidCount( int32 Count )
	{
		return Count >= 0 && Count <= NDrawDispatch::MaxResourcesPerDispatch;
	}
}

bool NDrawDispatch::Encode( TArrayView<const FComputeDispatch> Dispatches, TArray<uint32>& OutWords )
{
	OutWords.Reset();
	if ( Dispatches.Num() <= 0 || Dispatches.Num() > MaxDispatches )
	{
		return false;
	}
	int64 TotalWords = FixedWords;
	for ( const FComputeDispatch& Dispatch : Dispatches )
	{
		if ( !Dispatch.Pipeline.IsValid() || !IsValidCount( Dispatch.Buffers.Num() ) || !IsValidCount( Dispatch.Textures.Num() ) || !IsValidCount( Dispatch.TextureViews.Num() ) )
		{
			return false;
		}
		TotalWords += EntryWords + static_cast<int64>( Dispatch.Buffers.Num() ) * HandleWords + static_cast<int64>( Dispatch.Textures.Num() ) * HandleWords
			+ static_cast<int64>( Dispatch.TextureViews.Num() ) * ViewWords;
	}
	if ( TotalWords + 1 > NDrawCommand::MaxWords )
	{
		return false;
	}
	OutWords.SetNum( static_cast<int32>( TotalWords ) );
	uint32* Out = OutWords.GetData();
	FDrawDispatchData Header;
	Header.NumDispatches = Dispatches.Num();
	FMemory::Memcpy( Out, &Header, sizeof( Header ) );
	Out += FixedWords;
	for ( const FComputeDispatch& Dispatch : Dispatches )
	{
		FDrawDispatchEntryData Entry;
		Entry.Pipeline = Dispatch.Pipeline.Value;
		Entry.GroupsX = Dispatch.GroupsX;
		Entry.GroupsY = Dispatch.GroupsY;
		Entry.GroupsZ = Dispatch.GroupsZ;
		Entry.NumBuffers = Dispatch.Buffers.Num();
		Entry.NumTextures = Dispatch.Textures.Num();
		Entry.NumTextureViews = Dispatch.TextureViews.Num();
		FMemory::Memcpy( Out, &Entry, sizeof( Entry ) );
		Out += EntryWords;
		for ( const FBufferResourceHandle& Buffer : Dispatch.Buffers )
		{
			WriteU64( Out, Buffer.Value );
			Out += HandleWords;
		}
		for ( const FTextureResourceHandle& Texture : Dispatch.Textures )
		{
			WriteU64( Out, Texture.Value );
			Out += HandleWords;
		}
		for ( const FComputeTextureView& View : Dispatch.TextureViews )
		{
			WriteU64( Out, View.Texture.Value );
			Out[2] = View.FirstMip;
			Out[3] = View.MipCount;
			Out += ViewWords;
		}
	}
	return true;
}

bool NDrawDispatch::Decode( const FDrawCommandView& Command, FDecodedDispatches& Out )
{
	Out.Dispatches.Reset();
	Out.Buffers.Reset();
	Out.Textures.Reset();
	Out.TextureViews.Reset();
	if ( Command.Type != EDrawCommand::Dispatch || Command.Flags != 0 || !Command.CanRead<FDrawDispatchData>() )
	{
		return false;
	}
	const FDrawDispatchData Header = Command.Read<FDrawDispatchData>();
	if ( Header.NumDispatches <= 0 || Header.NumDispatches > MaxDispatches )
	{
		return false;
	}
	// 1 回目: 長さと個数を全部検査して、後ろの配列の大きさを決める（配列を作り直して借りた場所が動かないように）。
	const uint32* Cursor = Command.Data + FixedWords;
	const uint32* const End = Command.Data + Command.NumDataWords;
	int32 TotalBuffers = 0;
	int32 TotalTextures = 0;
	int32 TotalViews = 0;
	for ( int32 Index = 0; Index < Header.NumDispatches; ++Index )
	{
		if ( End - Cursor < EntryWords )
		{
			return false;
		}
		FDrawDispatchEntryData Entry;
		FMemory::Memcpy( &Entry, Cursor, sizeof( Entry ) );
		if ( Entry.Pipeline == 0 || !IsValidCount( Entry.NumBuffers ) || !IsValidCount( Entry.NumTextures ) || !IsValidCount( Entry.NumTextureViews ) )
		{
			return false;
		}
		const int64 Words = EntryWords + static_cast<int64>( Entry.NumBuffers ) * HandleWords + static_cast<int64>( Entry.NumTextures ) * HandleWords
			+ static_cast<int64>( Entry.NumTextureViews ) * ViewWords;
		if ( End - Cursor < Words )
		{
			return false;
		}
		Cursor += Words;
		TotalBuffers += Entry.NumBuffers;
		TotalTextures += Entry.NumTextures;
		TotalViews += Entry.NumTextureViews;
	}
	if ( Cursor != End )
	{
		return false; // 余りがあるのは、壊れた命令。
	}
	Out.Buffers.SetNum( TotalBuffers );
	Out.Textures.SetNum( TotalTextures );
	Out.TextureViews.SetNum( TotalViews );
	// 2 回目: 値を取り出して、計算ごとの借り先を作る。
	Cursor = Command.Data + FixedWords;
	int32 BufferBase = 0;
	int32 TextureBase = 0;
	int32 ViewBase = 0;
	for ( int32 Index = 0; Index < Header.NumDispatches; ++Index )
	{
		FDrawDispatchEntryData Entry;
		FMemory::Memcpy( &Entry, Cursor, sizeof( Entry ) );
		Cursor += EntryWords;
		for ( int32 Buffer = 0; Buffer < Entry.NumBuffers; ++Buffer )
		{
			Out.Buffers[BufferBase + Buffer] = FBufferResourceHandle( ReadU64( Cursor ) );
			Cursor += HandleWords;
		}
		for ( int32 Texture = 0; Texture < Entry.NumTextures; ++Texture )
		{
			Out.Textures[TextureBase + Texture] = FTextureResourceHandle( ReadU64( Cursor ) );
			Cursor += HandleWords;
		}
		for ( int32 View = 0; View < Entry.NumTextureViews; ++View )
		{
			FComputeTextureView& Value = Out.TextureViews[ViewBase + View];
			Value.Texture = FTextureResourceHandle( ReadU64( Cursor ) );
			Value.FirstMip = Cursor[2];
			Value.MipCount = Cursor[3];
			Cursor += ViewWords;
		}
		FComputeDispatch Dispatch;
		Dispatch.Pipeline = FComputePipelineHandle( Entry.Pipeline );
		Dispatch.GroupsX = Entry.GroupsX;
		Dispatch.GroupsY = Entry.GroupsY;
		Dispatch.GroupsZ = Entry.GroupsZ;
		Out.Dispatches.Add( Dispatch );
		BufferBase += Entry.NumBuffers;
		TextureBase += Entry.NumTextures;
		ViewBase += Entry.NumTextureViews;
	}
	// 3 回目: 配列が動かなくなってから、借り先を結ぶ。
	BufferBase = 0;
	TextureBase = 0;
	ViewBase = 0;
	Cursor = Command.Data + FixedWords;
	for ( int32 Index = 0; Index < Header.NumDispatches; ++Index )
	{
		FDrawDispatchEntryData Entry;
		FMemory::Memcpy( &Entry, Cursor, sizeof( Entry ) );
		Cursor += EntryWords + static_cast<int64>( Entry.NumBuffers ) * HandleWords + static_cast<int64>( Entry.NumTextures ) * HandleWords
			+ static_cast<int64>( Entry.NumTextureViews ) * ViewWords;
		FComputeDispatch& Dispatch = Out.Dispatches[Index];
		Dispatch.Buffers = TArrayView<const FBufferResourceHandle>( Out.Buffers.GetData() + BufferBase, Entry.NumBuffers );
		Dispatch.Textures = TArrayView<const FTextureResourceHandle>( Out.Textures.GetData() + TextureBase, Entry.NumTextures );
		Dispatch.TextureViews = TArrayView<const FComputeTextureView>( Out.TextureViews.GetData() + ViewBase, Entry.NumTextureViews );
		BufferBase += Entry.NumBuffers;
		TextureBase += Entry.NumTextures;
		ViewBase += Entry.NumTextureViews;
	}
	return true;
}
