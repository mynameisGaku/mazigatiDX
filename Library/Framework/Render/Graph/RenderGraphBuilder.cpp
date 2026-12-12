// SPDX-License-Identifier: MIT
#include "RenderGraphBuilder.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Core/Interfaces/Render/IRenderSurface.h"
#include "Library/Core/Types/Numeric.h"

namespace
{
	constexpr int32 MaxPasses = 256; // 1グラフで保持する描画パス数。
	constexpr int32 MaxTextures = 1024; // 取り込む画像数と各パスの入力数。

	// 登録時に確認できる設定を調べる。
	bool ValidDesc( const FRenderGraphPassDesc& Desc )
	{
		return !Desc.Name.IsEmpty() && Desc.Reads.Num() <= MaxTextures && Desc.Colors.Num() > 0 && Desc.Colors.Num() <= static_cast<int32>( FRenderTargetPassDesc::MaxColorTargets ) && NMath::IsFinite( Desc.ClearDepth ) && Desc.ClearDepth >= 0.0f && Desc.ClearDepth <= 1.0f;
	}

	// 検査対象のパス名と拒否理由を返す。
	bool Fail( FString* OutError, const FString& Name, const char* Reason )
	{
		if ( OutError ) { *OutError = FString::Printf( "%s: %s", *Name, Reason ); }
		return false;
	}
}

bool CRenderGraphBuilder::ImportTexture( FTextureResourceHandle Texture, bool bHasContents )
{
	if ( bExecuting || Images.Num() || ( !Passes.IsEmpty() && Passes[0].Draw ) || !Texture.IsValid() || Textures.Num() >= MaxTextures || Textures.Contains( Texture.Value ) ) { return false; }
	Textures.Add( Texture.Value, bHasContents );
	return true;
}

int32 CRenderGraphBuilder::FindPass( const FString& Name ) const
{
	for ( int32 Index = 0; Index < Passes.Num(); ++Index )
	{
		if ( Passes[Index].GetName() == Name ) { return Index; }
	}
	return INDEX_NONE;
}

bool CRenderGraphBuilder::InsertAt( int32 Position, FPass Pass )
{
	if ( bExecuting || Position < 0 || Position > Passes.Num() || Passes.Num() >= MaxPasses || FindPass( Pass.GetName() ) != INDEX_NONE ) { return false; }
	if ( ( Pass.Draw && Textures.Num() ) || ( !Pass.Draw && Images.Num() ) ) { return false; }
	if ( !Passes.IsEmpty() && static_cast<bool>( Passes[0].Draw ) != static_cast<bool>( Pass.Draw ) ) { return false; }
	Passes.Insert( MoveTemp( Pass ), Position );
	return true;
}

bool CRenderGraphBuilder::InsertCopyAt( int32 Position, const FString& Name, FTextureResourceHandle Source, FTextureResourceHandle Destination )
{
	if ( Name.IsEmpty() || !Source.IsValid() || !Destination.IsValid() || Source == Destination ) { return false; }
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
	return Callback && ValidDesc( Desc ) && InsertAt( Passes.Num(), FPass{ Desc, MoveTemp( Callback ), {}, {}, {}, {} } );
}

bool CRenderGraphBuilder::InsertPassBefore( const FString& Anchor, const FRenderGraphPassDesc& Desc, PassCallback Callback )
{
	return Callback && ValidDesc( Desc ) && InsertAt( FindPass( Anchor ), FPass{ Desc, MoveTemp( Callback ), {}, {}, {}, {} } );
}

bool CRenderGraphBuilder::InsertPassAfter( const FString& Anchor, const FRenderGraphPassDesc& Desc, PassCallback Callback )
{
	const int32 Position = FindPass( Anchor ); // 名前がない場合は位置を推測しない。
	return Position != INDEX_NONE && Callback && ValidDesc( Desc ) && InsertAt( Position + 1, FPass{ Desc, MoveTemp( Callback ), {}, {}, {}, {} } );
}

bool CRenderGraphBuilder::ReplacePass( const FString& Name, PassCallback Callback )
{
	if ( bExecuting || !Callback ) { return false; }
	const int32 Position = FindPass( Name ); // 登録時の画像と位置を保ち、実行処理だけを更新する。
	if ( Position == INDEX_NONE || Passes[Position].Draw || Passes[Position].CopySource.IsValid() ) { return false; }
	Passes[Position].Callback = MoveTemp( Callback );
	return true;
}

bool CRenderGraphBuilder::ReplacePass( const FRenderGraphPassDesc& Desc, PassCallback Callback )
{
	if ( bExecuting || !Callback || !ValidDesc( Desc ) ) { return false; }
	const int32 Position = FindPass( Desc.Name ); // 元の前後関係を維持する。
	if ( Position == INDEX_NONE || Passes[Position].Draw || Passes[Position].CopySource.IsValid() ) { return false; }
	Passes[Position] = FPass{ Desc, MoveTemp( Callback ), {}, {}, {}, {} };
	return true;
}

bool CRenderGraphBuilder::Validate( FString* OutError ) const
{
	if ( !Passes.IsEmpty() && Passes[0].Draw ) { return ValidateDrawPasses( OutError ); }
	TMap<uint64, bool> Ready = Textures; // 検査は取り込み時の状態を変更しない。
	for ( const FPass& Pass : Passes )
	{
		const FRenderGraphPassDesc& Desc = Pass.Desc; // 同じパスの読み書きを照合する。
		if ( Pass.CopySource.IsValid() )
		{
			const bool* Contents = Ready.Find( Pass.CopySource.Value ); // コピー元には先行パスまたは外部の内容が必要。
			if ( !Contents || !*Contents ) { return Fail( OutError, Desc.Name, "copy source is not initialized or imported" ); }
			bool* Destination = Ready.Find( Pass.CopyDestination.Value ); // 全面を複写するので先の初期値は不要。
			if ( !Destination ) { return Fail( OutError, Desc.Name, "copy destination is not imported" ); }
			*Destination = true;
			continue;
		}
		TArray<FTextureResourceHandle> Writes; // 色と明示的な深度の両方を調べる。
		const auto AddWrite = [&]( FTextureResourceHandle Handle, bool bClear )
		{
			const bool* Contents = Ready.Find( Handle.Value ); // 先行パスまたは外部の有効な内容。
			if ( !Contents || ( !*Contents && !bClear ) || Writes.Contains( Handle ) || Desc.Reads.Contains( Handle ) ) { return false; }
			Writes.Add( Handle );
			return true;
		};
		for ( const FRenderTargetColorAttachment& Color : Desc.Colors )
		{
			if ( !AddWrite( Color.Target, Color.bClear ) ) { return Fail( OutError, Desc.Name, "invalid color attachment, overlapping access, or load before initialization" ); }
		}
		if ( Desc.Depth.IsValid() && !AddWrite( Desc.Depth, Desc.bClearDepth ) ) { return Fail( OutError, Desc.Name, "invalid depth attachment, overlapping access, or load before initialization" ); }
		for ( const FTextureResourceHandle Read : Desc.Reads )
		{
			const bool* Contents = Ready.Find( Read.Value ); // 読み取りには別パスまたは外部の先行書き込みが必要。
			if ( !Contents || !*Contents ) { return Fail( OutError, Desc.Name, "read before initialization or texture not imported" ); }
		}
		for ( const FTextureResourceHandle Write : Writes ) { Ready[Write.Value] = true; }
	}
	if ( OutError ) { OutError->Empty(); }
	return true;
}

bool CRenderGraphBuilder::Execute( IRenderSurface& Surface, FString* OutError )
{
	if ( bExecuting ) { return Fail( OutError, "RenderGraph", "already executing" ); }
	if ( Images.Num() || ( !Passes.IsEmpty() && Passes[0].Draw ) ) { return Fail( OutError, "RenderGraph", "draw passes require Record" ); }
	if ( !Validate( OutError ) ) { return false; }
	bExecuting = true;
	bool bSuccess = true; // 失敗時にフラグを戻してから返す。
	for ( const FPass& Pass : Passes )
	{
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
	if ( bExecuting || Textures.Num() || ( !Passes.IsEmpty() && !Passes[0].Draw ) || !Image.IsValid() || Images.Num() >= MaxTextures || Images.Contains( Image.Value ) ) { return false; }
	Images.Add( Image.Value, bHasContents );
	return true;
}

bool CRenderGraphBuilder::InsertDrawAt( int32 Position, const FRenderGraphDrawPassDesc& Desc, DrawCallback Callback )
{
	if ( !Callback || Desc.Name.IsEmpty() || Desc.Reads.Num() > MaxTextures || Desc.Writes.Num() > MaxTextures || Desc.Loads.Num() > MaxTextures ) { return false; }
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
	if ( bExecuting || !Callback ) { return false; }
	const int32 Position = FindPass( Name ); // 既存の依存宣言は保持する。
	if ( Position == INDEX_NONE || !Passes[Position].Draw ) { return false; }
	Passes[Position].Draw = MoveTemp( Callback );
	bReplaced = true;
	return true;
}

bool CRenderGraphBuilder::ValidateDrawPasses( FString* OutError ) const
{
	TMap<int32, bool> Ready = Images; // 再記録でも取り込み時点の内容から検査する。
	for ( const FPass& Pass : Passes )
	{
		const auto& Desc = Pass.DrawDesc; // 一つのパスで同じ画像を読みながら書くことはできない。
		for ( const auto Image : Desc.Reads )
		{
			const bool* Initialized = Ready.Find( Image.Value ); // 直前までに書いたか。
			if ( !Initialized || !*Initialized ) { return Fail( OutError, Desc.Name, "uninitialized or missing input image" ); }
		}
		TArray<FImageHandle> Outputs; // 全面上書きと追記を合わせて重複を検出する。
		for ( const auto* Targets : { &Desc.Writes, &Desc.Loads } )
		{
			for ( const auto Image : *Targets )
			{
				bool* Initialized = Ready.Find( Image.Value ); // 追記には既存の画像が必要。
				if ( !Initialized || ( Targets == &Desc.Loads && !*Initialized ) || Desc.Reads.Contains( Image ) || Outputs.Contains( Image ) ) { return Fail( OutError, Desc.Name, "invalid output, conflicting access or load before initialization" ); }
				Outputs.Add( Image );
				*Initialized = true;
			}
		}
	}
	if ( OutError ) { OutError->Empty(); }
	return true;
}

bool CRenderGraphBuilder::Record( FDrawContext& Draw, FString* OutError )
{
	if ( bExecuting || Textures.Num() || ( !Passes.IsEmpty() && !Passes[0].Draw ) ) { return Fail( OutError, "RenderGraph", "expected an idle draw graph" ); }
	if ( !Validate( OutError ) ) { return false; }
	bExecuting = true;
	const bool bRecorded = Draw.TryRecord( [&]()
	{
		for ( const FPass& Pass : Passes )
		{
			const int32 Start = Draw.GetNumWords(); // 記録先の外側を閉じる命令と閉じ忘れを検出する。
			if ( !Pass.Draw( Draw ) ) { return Fail( OutError, Pass.GetName(), "draw callback failed" ); }
			const auto Words = Draw.GetCommands(); // 追加分だけを検査する。
			if ( Words.NumWords == Start ) { continue; }
			int32 Depth = 0; // このパスで開いた描画先の数。
			bool bBalanced = true; // パスの外の描画先を閉じていないか。
			ForEachDrawCommand( FDrawSpan{ Words.Words + Start, Words.NumWords - Start }, [&]( const FDrawCommandView& Command )
			{
				if ( Command.Type == EDrawCommand::PushTarget ) { ++Depth; }
				if ( Command.Type == EDrawCommand::PopTarget && --Depth < 0 ) { bBalanced = false; }
			} );
			if ( !bBalanced || Depth != 0 ) { return Fail( OutError, Pass.GetName(), "unbalanced draw targets" ); }
		}
		return true;
	} );
	bExecuting = false;
	return bRecorded;
}
