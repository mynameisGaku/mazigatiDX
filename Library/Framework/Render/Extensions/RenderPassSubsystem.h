// SPDX-License-Identifier: MIT
#pragma once

#include "RenderPassDelegate.h"
#include "Library/Framework/Render/Scene/SceneRenderInputs.h"
#include "Library/Framework/Subsystem/AppSubsystem.h"

// アプリが所有するシーン全体の描画拡張。モデルの種類や有無を問わず、ゲームスレッドで使う。
class CRenderPassSubsystem final : public CAppSubsystem
{
public:
	// オブジェクトと ECS の描画を実行する前にパスを登録する。
	TRenderPassDelegate<FSceneRenderInputs>& GetPreRenderDelegateEx() { return PreRender; }
	// シーンの描画後、デバッグ表示と OnDraw の前にパスを登録する。
	TRenderPassDelegate<FSceneRenderInputs>& GetPostRenderDelegateEx() { return PostRender; }
	// 登録がなければグラフの作成と画面寸法の取得を省ける。
	bool HasBindings() const { return PreRender.IsBound() || PostRender.IsBound(); }
	// アプリ終了時に登録を解除する。
	void Deinitialize() override;

private:
	TRenderPassDelegate<FSceneRenderInputs> PreRender; // 空や背景などを先に描く処理。
	TRenderPassDelegate<FSceneRenderInputs> PostRender; // 画面の保存や合成などを行う処理。
};
