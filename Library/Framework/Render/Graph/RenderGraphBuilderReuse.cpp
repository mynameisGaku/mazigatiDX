// SPDX-License-Identifier: MIT
#include "RenderGraphBuilder.h"

#include "Library/Core/Thread/GameThread.h"

bool CRenderGraphBuilder::EndLifetime( FTextureResourceHandle Texture )
{
	return Path == EPath::Direct && OwnedTextures.Contains( Texture.Value ) && !Textures[Texture.Value] && CloseLifetime( Texture.Value, false );
}

bool CRenderGraphBuilder::EndLifetime( FImageHandle Image )
{
	return Path == EPath::Draw && IsInGameThread() && RecordedImages.Contains( Image.Value ) && CloseLifetime( Image.Value, false );
}

bool CRenderGraphBuilder::EndLifetime( FBufferResourceHandle Buffer )
{
	return ( Path != EPath::Draw || IsInGameThread() ) && ScratchBuffers.Contains( Buffer.Value ) && CloseLifetime( Buffer.Value, true );
}

FTextureResourceHandle CRenderGraphBuilder::ReuseTexture( const FOwnedTexture& Info )
{
	for ( auto& Pair : ImageLifetimes )
	{
		if ( Pair.Value.Start != INDEX_NONE )
		{
			continue;
		}
		const auto& Old = OwnedTextures[Pair.Key]; // 深度と R32Float の色は形式が同じでも用途が違う。
		if ( Old.Owner != Info.Owner || Old.Use != Info.Use || Old.Format != Info.Format || Old.Width != Info.Width || Old.Height != Info.Height )
		{
			continue;
		}
		Pair.Value.Start = Passes.Num();
		++ReuseCount;
		return FTextureResourceHandle( Pair.Key );
	}
	return {};
}

FImageHandle CRenderGraphBuilder::ReuseDrawImage( ITextureBackend& Owner, const FRenderTargetDesc& Desc, bool bCompute )
{
	for ( auto& Pair : ImageLifetimes )
	{
		if ( Pair.Value.Start != INDEX_NONE )
		{
			continue;
		}
		const int32 Number = static_cast<int32>( Pair.Key ); // 記録用の履歴はアセット番号で管理する。
		const auto& Old = RecordedImages[Number]; // 命令が保持する所有権は増やさない。
		if ( Old.Owner != &Owner || Old.bCompute != bCompute )
		{
			continue;
		}
		const auto& D = Old.Desc; // 色と専用深度を含む組全体の仕様を合わせる。
		if ( D.Width != Desc.Width || D.Height != Desc.Height || D.Format != Desc.Format || D.Channels != Desc.Channels || D.bAlpha != Desc.bAlpha || D.bDepth != Desc.bDepth || D.MultiSamples != Desc.MultiSamples )
		{
			continue;
		}
		Pair.Value.Start = Passes.Num();
		++ReuseCount;
		return FImageHandle( Number );
	}
	return {};
}

FBufferResourceHandle CRenderGraphBuilder::CreateScratchBuffer( IRenderBufferResources& Owner, int32 NumBytes )
{
	return AcquireScratchBuffer( Owner, NumBytes, EPath::Direct );
}

FBufferResourceHandle CRenderGraphBuilder::CreateDrawScratchBuffer( IRenderBufferResources& Owner, int32 NumBytes )
{
	return AcquireScratchBuffer( Owner, NumBytes, EPath::Draw );
}

bool CRenderGraphBuilder::IsScratchSizeValid( int32 NumBytes )
{
	constexpr int32 Limit = 64 * 1024 * 1024; // 初回転送のための CPU 側の確保を制限する。
	return NumBytes > 0 && NumBytes <= Limit && NumBytes % 4 == 0;
}

FBufferResourceHandle CRenderGraphBuilder::AcquireScratchBuffer( IRenderBufferResources& Owner, int32 NumBytes, EPath Required )
{
	if ( bExecuting || ( Path != EPath::Undecided && Path != Required ) || ( Required == EPath::Draw && !IsInGameThread() ) || !IsScratchSizeValid( NumBytes ) )
	{
		return {};
	}
	for ( auto& Pair : BufferLifetimes )
	{
		if ( Pair.Value.Start != INDEX_NONE )
		{
			continue;
		}
		const auto& Old = ScratchBuffers[Pair.Key]; // 読み書き可能な同じ長さの作業領域だけを候補にする。
		if ( Old.Owner != &Owner || Old.Size != NumBytes )
		{
			continue;
		}
		Pair.Value.Start = Passes.Num();
		++ReuseCount;
		return FBufferResourceHandle( Pair.Key );
	}
	if ( Buffers.Num() + GetTransientRequestCount() >= MaxResources )
	{
		return {};
	}
	TArray<uint8> Bytes; // 作成元は初期転送を要求する。再利用では転送そのものを省く。
	Bytes.Init( 0, NumBytes );
	const auto Access = ERenderBufferShaderAccess::ReadWrite; // 最初の計算で必ず全体を書き換える。
	const auto Buffer = Required == EPath::Draw ? CreateDrawBuffer( Owner, Bytes, Access ) : CreateBuffer( Owner, Bytes, Access ); // 返却先は既存の所有処理で保持する。
	if ( Buffer.IsValid() )
	{
		ScratchBuffers.Add( Buffer.Value, FScratchBuffer{ &Owner, NumBytes } );
		Buffers[Buffer.Value] = false;
	}
	return Buffer;
}
