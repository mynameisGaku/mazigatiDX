// SPDX-License-Identifier: MIT
#include "RenderGraphBuilder.h"
#include "Library/Core/Interfaces/Render/ITextureDrawSource.h"
#include "Library/Framework/Render/Draw/DrawDispatchData.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Core/Interfaces/Render/IRenderSurface.h"
#include "Library/Core/Types/Numeric.h"

namespace
{
	constexpr int32 MaxPasses = 256; // 1グラフで保持する描画パス数。
	constexpr int32 MaxInputs = 1024; // 各パスに宣言できる入力の上限。

	// 登録時に確認できる設定を調べる。
	bool ValidDesc( const FRenderGraphPassDesc& Desc )
	{
		return !Desc.Name.IsEmpty() && Desc.Reads.Num() <= MaxInputs && Desc.Colors.Num() > 0 && Desc.Colors.Num() <= static_cast<int32>( FRenderTargetPassDesc::MaxColorTargets ) && NMath::IsFinite( Desc.ClearDepth ) && Desc.ClearDepth >= 0.0f && Desc.ClearDepth <= 1.0f;
	}

	// 検査対象のパス名と拒否理由を返す。
	bool Fail( FString* OutError, const FString& Name, const char* Reason )
	{
		if ( OutError )
		{
			*OutError = FString::Printf( "%s: %s", *Name, Reason );
		}
		return false;
	}

	using EAccess = FRenderGraphComputePassDesc::EAccess; // 計算による初期内容の利用方法。

	// 一つの計算で同じ資源を別のスロットに割り当てない。画像とバッファは別々に検査する。
	template<typename TBindings>
	bool ValidBindings( const TBindings& Bindings )
	{
		if ( Bindings.Num() > NDrawDispatch::MaxResourcesPerDispatch )
		{
			return false;
		}
		for ( int32 Index = 0; Index < Bindings.Num(); ++Index )
		{
			const auto& Slot = Bindings[Index]; // 現在のスロットの番号と用途。
			if ( !Slot.IsValid() || Slot.Access > EAccess::ReadWrite )
			{
				return false;
			}
			for ( int32 Previous = 0; Previous < Index; ++Previous )
			{
				if ( Bindings[Previous].Matches( Slot ) )
				{
					return false;
				}
			}
		}
		return true;
	}

	// 命令へ変換できる範囲と、登録後に変わらない項目を調べる。
	bool ValidCompute( const FRenderGraphComputePassDesc& Desc )
	{
		const auto ValidGroups = []( uint32 Count ) { return Count > 0 && Count <= 65535; }; // 一軸に指定できるグループ数。
		return !Desc.Name.IsEmpty() && Desc.Pipeline.IsValid() && ValidGroups( Desc.GroupsX ) && ValidGroups( Desc.GroupsY ) && ValidGroups( Desc.GroupsZ ) && ValidBindings( Desc.Buffers ) && ValidBindings( Desc.Textures );
	}

	// 描画パスと同じ画像の初期化状態を参照する。先行する計算の出力は次の計算や描画からも読める。
	template<typename TFindTexture>
	bool ValidateCompute( const FRenderGraphComputePassDesc& Desc, TMap<uint64, bool>& ReadyBuffers, TFindTexture FindTexture, FString* OutError )
	{
		const auto Use = []( bool* Ready, EAccess Access )
		{
			if ( !Ready || ( !*Ready && Access != EAccess::Write ) )
			{
				return false;
			}
			*Ready = true;
			return true;
		};
		for ( const auto& Slot : Desc.Buffers )
		{
			if ( !Slot.Transient.IsValid() && !Use( ReadyBuffers.Find( Slot.Resource.Value ), Slot.Access ) )
			{
				return Fail( OutError, Desc.Name, "uninitialized or missing compute buffer" );
			}
		}
		for ( const auto& Slot : Desc.Textures )
		{
			if ( !Use( FindTexture( Slot.Resource.Value ), Slot.Access ) )
			{
				return Fail( OutError, Desc.Name, "uninitialized or missing compute texture" );
			}
		}
		return true;
	}

	// 連続する計算を順序どおりにまとめる。描画・コピーの境界と提出可能な命令数を越えない。
	template<typename TPasses, typename TResolve, typename TSubmit>
	bool SubmitComputePasses( const TPasses& Passes, int32& Index, TResolve Resolve, TSubmit Submit )
	{
		constexpr int32 MaxBatch = 32; // 共通経路の一回の提出量。命令の記録上限以内で区切る。
		static_assert( MaxBatch <= NDrawDispatch::MaxDispatches );
		int32 Count = 0; // 連続する計算の数。
		int32 BufferCount = 0; // 番号の配列を途中で移動させないために先に合計する。
		int32 TextureCount = 0; // 同じく画像スロットの総数。
		while ( Count < MaxBatch && Index + Count < Passes.Num() && Passes[Index + Count].Compute )
		{
			const auto& Desc = *Passes[Index + Count].Compute; // 登録済みの配列は各命令の上限を検査済み。
			BufferCount += Desc.Buffers.Num();
			TextureCount += Desc.Textures.Num();
			++Count;
		}
		FComputeDispatch Commands[MaxBatch]; // 提出先は呼び出し中だけこの配列を借りる。
		TArray<FBufferResourceHandle> Buffers; // 実体を確定したバッファの番号。
		TArray<FTextureResourceHandle> Textures; // 画像の番号。
		Buffers.Reserve( BufferCount );
		Textures.Reserve( TextureCount );
		for ( int32 Offset = 0; Offset < Count; ++Offset )
		{
			const auto& Desc = *Passes[Index + Offset].Compute; // 元のパス順と各スロットの順序を保つ。
			const int32 FirstBuffer = Buffers.Num(); // この命令に渡すバッファの先頭。
			const int32 FirstTexture = Textures.Num(); // この命令に渡す画像の先頭。
			for ( const auto& Slot : Desc.Buffers )
			{
				Buffers.Add( Slot.Transient.IsValid() ? Resolve( Slot.Transient ) : Slot.Resource );
			}
			for ( const auto& Slot : Desc.Textures )
			{
				Textures.Add( Slot.Resource );
			}
			const TArrayView<const FBufferResourceHandle> BufferView( Desc.Buffers.IsEmpty() ? nullptr : Buffers.GetData() + FirstBuffer, Desc.Buffers.Num() ); // この命令だけの参照。
			const TArrayView<const FTextureResourceHandle> TextureView( Desc.Textures.IsEmpty() ? nullptr : Textures.GetData() + FirstTexture, Desc.Textures.Num() ); // 空なら番号を渡さない。
			Commands[Offset] = FComputeDispatch{ Desc.Pipeline, BufferView, Desc.GroupsX, Desc.GroupsY, Desc.GroupsZ, TextureView };
		}
		Index += Count - 1;
		return Submit( TArrayView<const FComputeDispatch>( Commands, Count ) );
	}
}

bool CRenderGraphBuilder::ImportBuffer( FBufferResourceHandle Buffer, bool bHasContents )
{
	if ( bExecuting || !Buffer.IsValid() || Buffers.Num() + GetTransientRequestCount() >= MaxResources || Buffers.Contains( Buffer.Value ) )
	{
		return false;
	}
	Buffers.Add( Buffer.Value, bHasContents );
	return true;
}

bool CRenderGraphBuilder::BindComputeImage( FImageHandle Image, ITextureDrawSource& Source, FTextureResourceHandle& OutTexture )
{
	if ( bExecuting || !Images.Contains( Image.Value ) )
	{
		return false;
	}
	FTextureResourceHandle Texture; // 所有元で番号を解決し、アセット番号からの推測を避ける。
	if ( !Source.GetTextureResource( Image.Value, Texture ) || !Texture.IsValid() )
	{
		return false;
	}
	if ( const int32* Existing = ComputeImages.Find( Texture.Value ) )
	{
		if ( *Existing != Image.Value )
		{
			return false;
		}
	}
	else
	{
		for ( const auto& Pair : ComputeImages )
		{
			if ( Pair.Value == Image.Value )
			{
				return false;
			}
		}
		ComputeImages.Add( Texture.Value, Image.Value );
	}
	OutTexture = Texture;
	return true;
}

bool CRenderGraphBuilder::InsertComputeAt( int32 Position, const FRenderGraphComputePassDesc& Desc )
{
	if ( bExecuting || Position < 0 || !ValidCompute( Desc ) || !AcceptsBuffers( Desc ) )
	{
		return false;
	}
	FPass Pass; // 命令の実行時まで、元の配列に依存しない複製を持つ。
	Pass.Compute = MakeShared<FRenderGraphComputePassDesc>( Desc );
	return InsertAt( Position, MoveTemp( Pass ) );
}

bool CRenderGraphBuilder::AddComputePass( const FRenderGraphComputePassDesc& Desc )
{
	return InsertComputeAt( Passes.Num(), Desc );
}

bool CRenderGraphBuilder::InsertComputePassBefore( const FString& Anchor, const FRenderGraphComputePassDesc& Desc )
{
	return InsertComputeAt( FindPass( Anchor ), Desc );
}

bool CRenderGraphBuilder::InsertComputePassAfter( const FString& Anchor, const FRenderGraphComputePassDesc& Desc )
{
	const int32 Position = FindPass( Anchor ); // 存在しない名前を先頭として扱わない。
	return Position != INDEX_NONE && InsertComputeAt( Position + 1, Desc );
}

bool CRenderGraphBuilder::ReplaceComputePass( const FRenderGraphComputePassDesc& Desc )
{
	if ( bExecuting || !ValidCompute( Desc ) || !AcceptsBuffers( Desc ) )
	{
		return false;
	}
	const int32 Position = FindPass( Desc.Name ); // 同じ位置の計算だけを入れ替える。
	if ( Position == INDEX_NONE || !Passes[Position].Compute )
	{
		return false;
	}
	InvalidateTransientBuffers();
	Passes[Position].Compute = MakeShared<FRenderGraphComputePassDesc>( Desc );
	return true;
}


bool CRenderGraphBuilder::ImportTexture( FTextureResourceHandle Texture, bool bHasContents )
{
	if ( bExecuting || Path == EPath::Draw || !Texture.IsValid() || Textures.Num() >= MaxResources || Textures.Contains( Texture.Value ) )
	{
		return false;
	}
	Path = EPath::Direct;
	Textures.Add( Texture.Value, bHasContents );
	return true;
}

int32 CRenderGraphBuilder::FindPass( const FString& Name ) const
{
	for ( int32 Index = 0; Index < Passes.Num(); ++Index )
	{
		if ( Passes[Index].GetName() == Name )
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

bool CRenderGraphBuilder::InsertAt( int32 Position, FPass Pass )
{
	if ( bExecuting || Position < 0 || Position > Passes.Num() || Passes.Num() >= MaxPasses || FindPass( Pass.GetName() ) != INDEX_NONE )
	{
		return false;
	}
	if ( !Pass.Compute )
	{
		const EPath Required = Pass.Draw ? EPath::Draw : EPath::Direct; // 計算パスはどちらの入口でも扱う。
		if ( Path != EPath::Undecided && Path != Required )
		{
			return false;
		}
		Path = Required;
	}
	if ( Pass.Compute )
	{
		InvalidateTransientBuffers();
	}
	Pass.Serial = Passes.Num();
	Passes.Insert( MoveTemp( Pass ), Position );
	return true;
}

bool CRenderGraphBuilder::InsertCopyAt( int32 Position, const FString& Name, FTextureResourceHandle Source, FTextureResourceHandle Destination )
{
	if ( Name.IsEmpty() || !Source.IsValid() || !Destination.IsValid() || Source == Destination )
	{
		return false;
	}
	FPass Pass; // コピーは色描画先を開かず、元と先を命令に渡す。
	Pass.Desc.Name = Name;
	Pass.CopySource = Source;
	Pass.CopyDestination = Destination;
	return InsertAt( Position, MoveTemp( Pass ) );
}

bool CRenderGraphBuilder::AddTextureCopyPass( const FString& Name, FTextureResourceHandle Source, FTextureResourceHandle Destination )
{
	return InsertCopyAt( Passes.Num(), Name, Source, Destination );
}

bool CRenderGraphBuilder::InsertTextureCopyPassAfter( const FString& Anchor, const FString& Name, FTextureResourceHandle Source, FTextureResourceHandle Destination )
{
	const int32 Position = FindPass( Anchor ); // コピーは生成パスとその使用側の間に差し込める。
	return Position != INDEX_NONE && InsertCopyAt( Position + 1, Name, Source, Destination );
}

bool CRenderGraphBuilder::AddPass( const FRenderGraphPassDesc& Desc, PassCallback Callback )
{
	return Callback && ValidDesc( Desc ) && InsertAt( Passes.Num(), FPass{ Desc, MoveTemp( Callback ), {}, {}, {}, {}, {} } );
}

bool CRenderGraphBuilder::InsertPassBefore( const FString& Anchor, const FRenderGraphPassDesc& Desc, PassCallback Callback )
{
	return Callback && ValidDesc( Desc ) && InsertAt( FindPass( Anchor ), FPass{ Desc, MoveTemp( Callback ), {}, {}, {}, {}, {} } );
}

bool CRenderGraphBuilder::InsertPassAfter( const FString& Anchor, const FRenderGraphPassDesc& Desc, PassCallback Callback )
{
	const int32 Position = FindPass( Anchor ); // 名前がない場合は位置を推測しない。
	return Position != INDEX_NONE && Callback && ValidDesc( Desc ) && InsertAt( Position + 1, FPass{ Desc, MoveTemp( Callback ), {}, {}, {}, {}, {} } );
}

bool CRenderGraphBuilder::ReplacePass( const FString& Name, PassCallback Callback )
{
	if ( bExecuting || !Callback )
	{
		return false;
	}
	const int32 Position = FindPass( Name ); // 登録時の画像と位置を保ち、実行処理だけを更新する。
	if ( Position == INDEX_NONE || !Passes[Position].Callback )
	{
		return false;
	}
	Passes[Position].Callback = MoveTemp( Callback );
	return true;
}

bool CRenderGraphBuilder::ReplacePass( const FRenderGraphPassDesc& Desc, PassCallback Callback )
{
	if ( bExecuting || !Callback || !ValidDesc( Desc ) )
	{
		return false;
	}
	const int32 Position = FindPass( Desc.Name ); // 元の前後関係を維持する。
	if ( Position == INDEX_NONE || !Passes[Position].Callback )
	{
		return false;
	}
	Passes[Position].Desc = Desc;
	Passes[Position].Callback = MoveTemp( Callback );
	return true;
}

bool CRenderGraphBuilder::Validate( FString* OutError ) const
{
	if ( !ValidateLifetimes( OutError ) || !ValidateTransientBuffers( OutError ) )
	{
		return false;
	}
	if ( Path == EPath::Draw )
	{
		return ValidateDrawPasses( OutError );
	}
	const bool bHasOwned = OwnedTextures.Num() != 0 || OwnedBuffers.Num() != 0; // 借用だけのグラフでは追加の検索を省く。
	TMap<uint64, bool> Ready = Textures; // 検査は取り込み時の状態を変更しない。
	TMap<uint64, bool> ReadyBuffers = Buffers; // 検査のたびに取り込み時の状態から始める。
	for ( const FPass& Pass : Passes )
	{
		if ( bHasOwned && !CheckOwnedResources( Pass ) )
		{
			return Fail( OutError, Pass.GetName(), "incompatible graph resource use, format or size" );
		}
		if ( Pass.Compute )
		{
			if ( !ValidateCompute( *Pass.Compute, ReadyBuffers, [&]( uint64 Number ) { return Ready.Find( Number ); }, OutError ) )
			{
				return false;
			}
			continue;
		}
		const FRenderGraphPassDesc& Desc = Pass.Desc; // 同じパスの読み書きを照合する。
		if ( Pass.CopySource.IsValid() )
		{
			const bool* Contents = Ready.Find( Pass.CopySource.Value ); // コピー元には先行パスまたは外部の内容が必要。
			if ( !Contents || !*Contents )
			{
				return Fail( OutError, Desc.Name, "copy source is not initialized or imported" );
			}
			bool* Destination = Ready.Find( Pass.CopyDestination.Value ); // 全面を複写するので先の初期値は不要。
			if ( !Destination )
			{
				return Fail( OutError, Desc.Name, "copy destination is not imported" );
			}
			*Destination = true;
			continue;
		}
		TArray<FTextureResourceHandle> Writes; // 色と明示的な深度の両方を調べる。
		const auto AddWrite = [&]( FTextureResourceHandle Handle, bool bClear )
		{
			const bool* Contents = Ready.Find( Handle.Value ); // 先行パスまたは外部の有効な内容。
			if ( !Contents || ( !*Contents && !bClear ) || Writes.Contains( Handle ) || Desc.Reads.Contains( Handle ) )
			{
				return false;
			}
			Writes.Add( Handle );
			return true;
		};
		for ( const FRenderTargetColorAttachment& Color : Desc.Colors )
		{
			if ( !AddWrite( Color.Target, Color.bClear ) )
			{
				return Fail( OutError, Desc.Name, "invalid color attachment, overlapping access, or load before initialization" );
			}
		}
		if ( Desc.Depth.IsValid() && !AddWrite( Desc.Depth, Desc.bClearDepth ) )
		{
			return Fail( OutError, Desc.Name, "invalid depth attachment, overlapping access, or load before initialization" );
		}
		for ( const FTextureResourceHandle Read : Desc.Reads )
		{
			const bool* Contents = Ready.Find( Read.Value ); // 読み取りには別パスまたは外部の先行書き込みが必要。
			if ( !Contents || !*Contents )
			{
				return Fail( OutError, Desc.Name, "read before initialization or texture not imported" );
			}
		}
		for ( const FTextureResourceHandle Write : Writes )
		{
			Ready[Write.Value] = true;
		}
	}
	if ( OutError )
	{
		OutError->Empty();
	}
	return true;
}

bool CRenderGraphBuilder::Execute( IRenderSurface& Surface, FString* OutError )
{
	if ( bExecuting )
	{
		return Fail( OutError, "RenderGraph", "already executing" );
	}
	if ( Path == EPath::Draw )
	{
		return Fail( OutError, "RenderGraph", "draw passes require Record" );
	}
	if ( !PrepareTransientBuffers( OutError ) )
	{
		return false;
	}
	bExecuting = true;
	bool bSuccess = true; // 失敗時にフラグを戻してから返す。
	for ( int32 Index = 0; Index < Passes.Num(); ++Index )
	{
		const FPass& Pass = Passes[Index]; // 計算をまとめる場合は先頭のパス名で報告する。
		if ( Pass.Compute )
		{
			if ( !SubmitComputePasses( Passes, Index, [this]( FRenderGraphBufferHandle Buffer ) { return ResolveTransientBuffer( Buffer ); }, [&]( auto Commands ) { return Surface.RecordCompute( Commands ); } ) )
			{
				bSuccess = Fail( OutError, Pass.GetName(), "compute recording failed" );
				break;
			}
			continue;
		}
		const FRenderGraphPassDesc& Desc = Pass.Desc; // 既存の描画先パスへ宣言を渡す。
		if ( Pass.CopySource.IsValid() )
		{
			if ( !Surface.RecordTextureCopy( Pass.CopySource, Pass.CopyDestination ) )
			{
				bSuccess = Fail( OutError, Desc.Name, "texture copy recording failed" );
				break;
			}
			continue;
		}
		FRenderTargetPassDesc Target; // GPU固有の状態遷移は描画先の実装が担当する。
		Target.ColorTargets = Desc.Colors;
		Target.DepthTarget = Desc.Depth;
		Target.ClearDepth = Desc.ClearDepth;
		Target.bClearDepth = Desc.bClearDepth;
		Target.bUseHierarchicalDepth = Desc.bUseHierarchicalDepth;
		if ( !Surface.BeginRenderTargetPass( Target ) )
		{
			bSuccess = Fail( OutError, Desc.Name, "begin render target pass failed" );
			break;
		}
		const FRenderCommandContext Context{ Surface.GetCanvas2D(), Surface.GetGeometry3D() }; // パス中だけ利用できる窓口。
		const bool bRecorded = Pass.Callback( Context ); // 処理の失敗でも開始済みのパスを必ず閉じる。
		const bool bEnded = Surface.EndRenderTargetPass(); // 既存の提出と描画先復帰を使う。
		if ( !bRecorded || !bEnded )
		{
			bSuccess = Fail( OutError, Desc.Name, bRecorded ? "end render target pass failed" : "pass callback failed" );
			break;
		}
	}
	bExecuting = false;
	return bSuccess;
}

bool CRenderGraphBuilder::ImportImage( FImageHandle Image, bool bHasContents )
{
	if ( bExecuting || Path == EPath::Direct || !Image.IsValid() || Images.Num() >= MaxResources || Images.Contains( Image.Value ) )
	{
		return false;
	}
	Path = EPath::Draw;
	Images.Add( Image.Value, bHasContents );
	return true;
}

bool CRenderGraphBuilder::InsertDrawAt( int32 Position, const FRenderGraphDrawPassDesc& Desc, DrawCallback Callback )
{
	if ( !Callback || Desc.Name.IsEmpty() || Desc.Reads.Num() > MaxInputs || Desc.Writes.Num() > MaxInputs || Desc.Loads.Num() > MaxInputs )
	{
		return false;
	}
	FPass Pass; // 描画対象と記録処理を一緒に所有する。
	Pass.DrawDesc = Desc;
	Pass.Draw = MoveTemp( Callback );
	return InsertAt( Position, MoveTemp( Pass ) );
}

bool CRenderGraphBuilder::AddPass( const FRenderGraphDrawPassDesc& Desc, DrawCallback Callback )
{
	return InsertDrawAt( Passes.Num(), Desc, MoveTemp( Callback ) );
}

bool CRenderGraphBuilder::InsertPassBefore( const FString& Anchor, const FRenderGraphDrawPassDesc& Desc, DrawCallback Callback )
{
	return InsertDrawAt( FindPass( Anchor ), Desc, MoveTemp( Callback ) );
}

bool CRenderGraphBuilder::InsertPassAfter( const FString& Anchor, const FRenderGraphDrawPassDesc& Desc, DrawCallback Callback )
{
	const int32 Position = FindPass( Anchor ); // 指定したパスの直後。
	return Position != INDEX_NONE && InsertDrawAt( Position + 1, Desc, MoveTemp( Callback ) );
}

bool CRenderGraphBuilder::ReplaceDrawPass( const FString& Name, DrawCallback Callback )
{
	if ( bExecuting || !Callback )
	{
		return false;
	}
	const int32 Position = FindPass( Name ); // 既存の依存宣言は保持する。
	if ( Position == INDEX_NONE || !Passes[Position].Draw )
	{
		return false;
	}
	Passes[Position].Draw = MoveTemp( Callback );
	bReplaced = true;
	return true;
}

bool CRenderGraphBuilder::ValidateDrawPasses( FString* OutError ) const
{
	TMap<int32, bool> Ready = Images; // 再記録でも取り込み時点の内容から検査する。
	TMap<uint64, bool> ReadyBuffers = Buffers; // 検査のたびに取り込み時の状態から始める。
	for ( const FPass& Pass : Passes )
	{
		if ( Pass.Compute )
		{
			if ( !RecordedOwners.References.IsEmpty() && !CheckRecordedAccess( *Pass.Compute ) )
			{
				return Fail( OutError, Pass.GetName(), "recorded resource cannot be written by compute" );
			}
			if ( !ValidateCompute( *Pass.Compute, ReadyBuffers, [&]( uint64 Number ) { const int32* Image = ComputeImages.Find( Number ); return Image ? Ready.Find( *Image ) : nullptr; }, OutError ) )
			{
				return false;
			}
			continue;
		}
		const auto& Desc = Pass.DrawDesc; // 一つのパスで同じ画像を読みながら書くことはできない。
		for ( const auto Image : Desc.Reads )
		{
			const bool* Initialized = Ready.Find( Image.Value ); // 直前までに書いたか。
			if ( !Initialized || !*Initialized )
			{
				return Fail( OutError, Desc.Name, "uninitialized or missing input image" );
			}
		}
		TArray<FImageHandle> Outputs; // 全面上書きと追記を合わせて重複を検出する。
		for ( const auto* Targets : { &Desc.Writes, &Desc.Loads } )
		{
			for ( const auto Image : *Targets )
			{
				const auto* Compute = RecordedImages.Find( Image.Value ); // 計算用の画像は描画先にできない。
				if ( Compute && Compute->bCompute )
				{
					return Fail( OutError, Desc.Name, "compute image cannot be a draw target" );
				}
				bool* Initialized = Ready.Find( Image.Value ); // 追記には既存の画像が必要。
				if ( !Initialized || ( Targets == &Desc.Loads && !*Initialized ) || Desc.Reads.Contains( Image ) || Outputs.Contains( Image ) )
				{
					return Fail( OutError, Desc.Name, "invalid output, conflicting access or load before initialization" );
				}
				Outputs.Add( Image );
				*Initialized = true;
			}
		}
	}
	if ( OutError )
	{
		OutError->Empty();
	}
	return true;
}

bool CRenderGraphBuilder::Record( FDrawContext& Draw, FString* OutError )
{
	if ( bExecuting || Path == EPath::Direct )
	{
		return Fail( OutError, "RenderGraph", "expected an idle draw graph" );
	}
	if ( !PrepareTransientBuffers( OutError ) )
	{
		return false;
	}
	bExecuting = true;
	const int32 Begin = Draw.GetNumWords(); // 空の記録では一時資源を引き渡さない。
	const bool bRecorded = Draw.TryRecord( [&]()
	{
		for ( int32 Index = 0; Index < Passes.Num(); ++Index )
		{
			const FPass& Pass = Passes[Index]; // 計算をまとめる場合は先頭のパス名で報告する。
			if ( Pass.Compute )
			{
				if ( !SubmitComputePasses( Passes, Index, [this]( FRenderGraphBufferHandle Buffer ) { return ResolveTransientBuffer( Buffer ); }, [&]( auto Commands ) { return Draw.Dispatch( Commands ); } ) )
				{
					return Fail( OutError, Pass.GetName(), "dispatch encoding failed" );
				}
				continue;
			}
			const int32 Start = Draw.GetNumWords(); // 記録先の外側を閉じる命令と閉じ忘れを検出する。
			if ( !Pass.Draw( Draw ) )
			{
				return Fail( OutError, Pass.GetName(), "draw callback failed" );
			}
			const auto Words = Draw.GetCommands(); // 追加分だけを検査する。
			if ( Words.NumWords == Start )
			{
				continue;
			}
			int32 Depth = 0; // このパスで開いた描画先の数。
			bool bBalanced = true; // パスの外の描画先を閉じていないか。
			ForEachDrawCommand( FDrawSpan{ Words.Words + Start, Words.NumWords - Start }, [&]( const FDrawCommandView& Command )
			{
				if ( Command.Type == EDrawCommand::PushTarget )
				{
					++Depth;
				}
				if ( Command.Type == EDrawCommand::PopTarget && --Depth < 0 )
				{
					bBalanced = false;
				}
			} );
			if ( !bBalanced || Depth != 0 )
			{
				return Fail( OutError, Pass.GetName(), "unbalanced draw targets" );
			}
		}
		if ( Draw.GetNumWords() > Begin && ( ( !RecordedOwners.References.IsEmpty() && !Draw.RetainResources( RecordedOwners ) ) || !RetainTransientBuffers( Draw ) ) )
		{
			return Fail( OutError, "RenderGraph", "too many recorded resource references" );
		}
		return true;
	} );
	bExecuting = false;
	return bRecorded;
}
