// SPDX-License-Identifier: MIT
#pragma once

#include "SceneRenderInputs.h"
#include "Library/Framework/Render/Graph/RenderGraphBuilder.h"

class IDrawExecutor;
class CRenderPassSubsystem;
class CRenderTarget;
class ISceneRenderPasses;
struct FSceneViewContext;

// シーン全体の提出順を決める。モデルビューや描画 API の状態を所有しない。
class CSceneRenderer
{
public:
	// シーン本体を一度だけ実行する。拡張が失敗しても本体は描き、失敗した段階の命令を破棄して false を返す。
	static bool RenderScene( const FSceneRenderInputs& Inputs, IDrawExecutor& Executor, CRenderPassSubsystem& Passes, const TCallable<void()>& RenderWorld, FString* OutError = nullptr );
	// ビューの提供側へ明示的に拡張を渡す。未使用なら空のビューとして各段階を一度通す。
	static bool RenderSceneWithView( const FSceneRenderInputs& Inputs, IDrawExecutor& Executor, CRenderPassSubsystem& Passes, const TCallable<void( FSceneViewContext& )>& RenderWorld, FString* OutError = nullptr );
	// 標準処理と拡張を共通の順序で組み立てる。登録だけを行い、グラフの記録は所有者に任せる。
	static bool BuildView( ISceneRenderPasses& Passes, CRenderGraphBuilder& Graph, FSceneViewContext* View, FString* OutError = nullptr );
	// 元の描画を基本パスとして一度実行する。描画先を直接使う場合とビューの取り込み失敗時に使う。
	static bool RenderDirectView( FSceneViewContext& View, IDrawExecutor& Executor, const TCallable<void()>& RenderWorld, FString* OutError );
	// 画面色をグラフ内の一時画像に保存するパスを追加する。寸法・確保・登録の失敗時は無効値。
	static FImageHandle CreateSceneColorCopy( CRenderGraphBuilder& Graph, const FSceneRenderInputs& Inputs, ITextureBackend& Owner, const FString& Name );
	// 画面色を保持する外部描画先を取り込み、コピーを登録する。未登録で画面と同じ寸法の RGBA8 が必要。
	static bool AddSceneColorCopyPass( CRenderGraphBuilder& Graph, const FSceneRenderInputs& Inputs, const TSharedPtr<CRenderTarget>& Destination, const FString& Name );
};
