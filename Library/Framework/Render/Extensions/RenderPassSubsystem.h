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
	// 深度先行描画の段階に追加する。標準処理がある場合はその直後に呼ぶ。
	TRenderPassDelegate<FSceneRenderInputs>& GetDepthPrepassDelegate() { return DepthPrepass; }
	// 不透明面の描画または面情報の出力の段階に追加する。標準処理がある場合はその直後に呼ぶ。
	TRenderPassDelegate<FSceneRenderInputs>& GetBasePassDelegate() { return BasePass; }
	// 影の準備の段階に追加する。標準処理がある場合はその直後に呼ぶ。
	TRenderPassDelegate<FSceneRenderInputs>& GetShadowsDelegate() { return Shadows; }
	// 照明と特殊な不透明材質の段階に追加する。標準処理がある場合はその直後に呼ぶ。
	TRenderPassDelegate<FSceneRenderInputs>& GetLightingDelegate() { return Lighting; }
	// 空の描画の段階に追加する。標準処理がある場合はその直後に呼ぶ。
	TRenderPassDelegate<FSceneRenderInputs>& GetSkyDelegate() { return Sky; }
	// 半透明の合成の段階に追加する。標準処理がある場合はその直後に呼ぶ。
	TRenderPassDelegate<FSceneRenderInputs>& GetTranslucencyDelegate() { return Translucency; }
	// 画面効果の段階に追加する。標準処理がある場合はその直後に呼ぶ。
	TRenderPassDelegate<FSceneRenderInputs>& GetPostProcessDelegate() { return PostProcess; }
	// ビューの途中に登録がある場合だけ共通グラフを使う。
	bool HasViewBindings() const;
	// シーンの描画後、デバッグ表示と OnDraw の前にパスを登録する。
	TRenderPassDelegate<FSceneRenderInputs>& GetPostRenderDelegateEx() { return PostRender; }
	// 登録がなければグラフの作成と画面寸法の取得を省ける。
	bool HasBindings() const { return PreRender.IsBound() || PostRender.IsBound() || HasViewBindings(); }
	// アプリ終了時に登録を解除する。
	void Deinitialize() override;

private:
	TRenderPassDelegate<FSceneRenderInputs> DepthPrepass; // 深度先行描画に参加する処理。
	TRenderPassDelegate<FSceneRenderInputs> BasePass; // 不透明面の描画または面情報の出力に参加する処理。
	TRenderPassDelegate<FSceneRenderInputs> Shadows; // 影の準備に参加する処理。
	TRenderPassDelegate<FSceneRenderInputs> Lighting; // 照明と特殊な不透明材質に参加する処理。
	TRenderPassDelegate<FSceneRenderInputs> Sky; // 空の描画に参加する処理。
	TRenderPassDelegate<FSceneRenderInputs> Translucency; // 半透明の合成に参加する処理。
	TRenderPassDelegate<FSceneRenderInputs> PostProcess; // 画面効果に参加する処理。
	TRenderPassDelegate<FSceneRenderInputs> PreRender; // 空や背景などを先に描く処理。
	TRenderPassDelegate<FSceneRenderInputs> PostRender; // 画面の保存や合成などを行う処理。
};
