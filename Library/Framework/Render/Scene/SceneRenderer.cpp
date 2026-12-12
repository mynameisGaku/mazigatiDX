// SPDX-License-Identifier: MIT
#include "SceneRenderer.h"

#include "Library/Core/Interfaces/Render/IDrawExecutor.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Extensions/RenderPassSubsystem.h"

namespace
{
	// 一つの段階を組み立ててから一括記録する。失敗した段階の命令は提出しない。
	bool RunPasses( const char* Stage, const TRenderPassDelegate<FSceneRenderInputs>& Delegate, const FSceneRenderInputs& Inputs, IDrawExecutor& Executor, FString* OutError )
	{
		if ( !Delegate.IsBound() )
		{
			return true;
		}
		CRenderGraphBuilder Graph; // 段階ごとに独立した画像の宣言と処理を集める。
		FDrawBuffer Commands; // この段階の実行中は一時資源も保持する。
		FDrawContext Draw( Commands ); // 通常の描画と同じ命令列へ変換する。
		FString Reason; // 初期化やパスの記録に失敗した場合の詳細。
		if ( !Delegate.Broadcast( Graph, Inputs ) || !Graph.Record( Draw, &Reason ) )
		{
			if ( OutError )
			{
				*OutError = FString::Printf( "%s: %s", Stage, Reason.IsEmpty() ? "pass registration failed" : *Reason );
			}
			return false;
		}
		if ( Draw.GetNumWords() > 0 )
		{
			Executor.Execute( Draw.GetCommands() );
		}
		return true;
	}

	// 画面を描き直さず、ここまでの結果を既存の画面コピー命令で画像に移す。
	bool AddColorCopy( CRenderGraphBuilder& Graph, const FSceneRenderInputs& Inputs, FImageHandle Image, const FString& Name )
	{
		FRenderGraphDrawPassDesc Pass; // この後に画像を読むパスはこの全面書き込みに依存する。
		Pass.Name = Name;
		Pass.Writes.Add( Image );
		return Graph.AddPass( Pass, [Image, Width = Inputs.Width, Height = Inputs.Height]( FDrawContext& Draw )
		{
			const int32 Before = Draw.GetNumWords(); // サイズ不正などで記録されなければ失敗する。
			Draw.CopyScreen( 0, 0, Width, Height, Image );
			return Draw.GetNumWords() > Before;
		} );
	}
}

bool CSceneRenderer::RenderScene( const FSceneRenderInputs& Inputs, IDrawExecutor& Executor, CRenderPassSubsystem& Passes, const TCallable<void()>& RenderWorld, FString* OutError )
{
	if ( OutError )
	{
		OutError->Empty();
	}
	if ( !IsInGameThread() || !RenderWorld )
	{
		if ( OutError )
		{
			*OutError = "Scene rendering requires a world callback on the game thread.";
		}
		return false;
	}

	// 1. 背景など、シーン本体より前に登録された描画。
	const bool bPrepared = RunPasses( "Scene.PreRender", Passes.GetPreRenderDelegateEx(), Inputs, Executor, OutError );

	// 2. 全オブジェクトと ECS。モデルビューを使う場合も通常描画へ戻る場合もここを一度だけ通る。
	RenderWorld();

	// 3. シーン全体を使う効果やキャプチャ。戻った後にシーンのオーバーレイと UI が描かれる。
	const bool bFinished = RunPasses( "Scene.PostRender", Passes.GetPostRenderDelegateEx(), Inputs, Executor, bPrepared ? OutError : nullptr );
	return bPrepared && bFinished;
}

FImageHandle CSceneRenderer::CreateSceneColorCopy( CRenderGraphBuilder& Graph, const FSceneRenderInputs& Inputs, ITextureBackend& Owner, const FString& Name )
{
	if ( Name.IsEmpty() )
	{
		return {};
	}
	const FRenderTargetDesc Desc{ Inputs.Width, Inputs.Height, false, false }; // 画面と同じ RGBA8、深度なし。
	const auto Image = Graph.CreateDrawTarget( Owner, Desc ); // 命令列が実行されるまで保持する。
	return Image.IsValid() && AddColorCopy( Graph, Inputs, Image, Name ) ? Image : FImageHandle();
}

bool CSceneRenderer::AddSceneColorCopyPass( CRenderGraphBuilder& Graph, const FSceneRenderInputs& Inputs, const TSharedPtr<CRenderTarget>& Destination, const FString& Name )
{
	if ( !Destination || Name.IsEmpty() )
	{
		return false;
	}
	const auto& Desc = Destination->GetDesc(); // 画面の色を変換せず、そのまま複写できるか調べる。
	if ( !Desc.IsValid() || Desc.Width != Inputs.Width || Desc.Height != Inputs.Height || Desc.Format != ERenderTargetFormat::Color8 || Desc.MultiSamples != 0 )
	{
		return false;
	}
	const auto Image = Destination->GetImageHandle(); // この番号の所有者は呼び出し側。
	return Graph.ImportImage( Image, false ) && AddColorCopy( Graph, Inputs, Image, Name );
}
