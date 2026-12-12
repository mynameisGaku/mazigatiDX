// SPDX-License-Identifier: MIT
#include "SceneRenderPasses.h"
#include "SceneRenderer.h"
#include "SceneViewContext.h"
#include "Library/Core/Interfaces/Render/IDrawExecutor.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Extensions/RenderPassSubsystem.h"

namespace
{
	// 直接描画では独立したオブジェクト命令の前後でグラフを区切る。
	class CDirectScenePasses final : public ISceneRenderPasses
	{
	public:
		// 画面の実行先と、元の順序でオブジェクトと ECS を描く処理を借りる。
		CDirectScenePasses( IDrawExecutor& InExecutor, const TCallable<void()>& InWorld ) : Executor( InExecutor ), World( InWorld ) {}

		// 深度の命令だけを先に提出し、シーン本体を一度だけ実行する。
		bool RenderBasePass( CRenderGraphBuilder& Graph ) override
		{
			if ( !Submit( Graph ) || !Graph.Reset() )
			{
				return false;
			}
			World();
			bDrewWorld = true;
			return true;
		}

		// 本体の後に追加された処理をまとめて提出する。
		bool RenderFinish( CRenderGraphBuilder& Graph ) override
		{
			return Submit( Graph );
		}

		bool bDrewWorld = false; // 前段の記録に失敗したときだけ、呼び出し側が本体を描く。
		FString Reason; // 記録できなかったパスの名前と理由。

	private:
		// 全パスの記録が成功するまで実行先に命令を渡さない。
		bool Submit( CRenderGraphBuilder& Graph )
		{
			FDrawBuffer Commands; // この段階の一時資源も実行まで保持する。
			FDrawContext Draw( Commands ); // 登録された処理を命令に変換する。
			if ( !Graph.Record( Draw, &Reason ) )
			{
				return false;
			}
			if ( Draw.GetNumWords() > 0 )
			{
				Executor.Execute( Draw.GetCommands() );
			}
			return true;
		}

		IDrawExecutor& Executor; // 今回の画面へ命令を提出する実行先。
		const TCallable<void()>& World; // 元の描画処理。
	};
}

bool CSceneRenderer::RenderDirectView( FSceneViewContext& View, IDrawExecutor& Executor, const TCallable<void()>& RenderWorld, FString* OutError )
{
	if ( !IsInGameThread() || !RenderWorld || View.bStarted )
	{
		return false;
	}
	if ( !View.Extensions.HasViewBindings() )
	{
		View.bStarted = true;
		RenderWorld();
		return true;
	}

	CRenderGraphBuilder Graph; // 深度先行描画と本体の後で記録を区切る。
	CDirectScenePasses Direct( Executor, RenderWorld ); // この呼び出し中だけ有効。
	View.bSucceeded = BuildView( Direct, Graph, &View, &Direct.Reason );
	if ( !Direct.bDrewWorld )
	{
		RenderWorld();
	}
	if ( !View.bSucceeded && OutError && OutError->IsEmpty() )
	{
		*OutError = MoveTemp( Direct.Reason );
	}
	return View.bSucceeded;
}
