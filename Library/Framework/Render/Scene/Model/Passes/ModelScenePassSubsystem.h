// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/Render/Extensions/RenderPassDelegate.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneGraphInputs.h"
#include "Library/Framework/Subsystem/AppSubsystem.h"

// アプリ内のモデルビューに共通する描画パスの拡張口。ゲームスレッドで登録と解除を行う。
class CModelScenePassSubsystem final : public CAppSubsystem
{
public:
	// ライト準備後。区画別の一覧を使う方式では一覧が書き込み済み。
	TRenderPassDelegate<FModelSceneGraphInputs>& GetPostLightsDelegate() { return PostLights; }
	// 深度先行描画の直後。先行描画がある場合だけ呼ぶ。
	TRenderPassDelegate<FModelSceneGraphInputs>& GetPostDepthPrepassDelegate() { return PostDepthPrepass; }
	// 面情報を書いた直後。Deferred 系だけで呼ぶ。
	TRenderPassDelegate<FModelSceneGraphInputs>& GetPostGBufferDelegate() { return PostGBuffer; }
	// 通常材質と特殊材質の不透明描画後。
	TRenderPassDelegate<FModelSceneGraphInputs>& GetPostOpaqueRenderDelegate() { return PostOpaqueRender; }
	// 必要な線形深度の変換後、半透明を合成する前。
	TRenderPassDelegate<FModelSceneGraphInputs>& GetPreTranslucencyDelegate() { return PreTranslucency; }
	// 半透明を含む色が完成した後、画面へ貼る前。
	TRenderPassDelegate<FModelSceneGraphInputs>& GetPreCompositeDelegate() { return PreComposite; }
	// ビューの最後。画面に合成する場合はその直後。
	TRenderPassDelegate<FModelSceneGraphInputs>& GetPostViewDelegate() { return PostView; }
	// 受け手がいなければ通常の描画でグラフ構築を省略できる。
	bool HasBindings() const;
	// アプリ終了時に保持していた処理をすべて外す。
	void Deinitialize() override;

private:
	TRenderPassDelegate<FModelSceneGraphInputs> PostLights; // ライト準備後。区画別の一覧を使う方式では一覧が書き込み済み。
	TRenderPassDelegate<FModelSceneGraphInputs> PostDepthPrepass; // 深度先行描画の直後。先行描画がある場合だけ呼ぶ。
	TRenderPassDelegate<FModelSceneGraphInputs> PostGBuffer; // 面情報を書いた直後。Deferred 系だけで呼ぶ。
	TRenderPassDelegate<FModelSceneGraphInputs> PostOpaqueRender; // 通常材質と特殊材質の不透明描画後。
	TRenderPassDelegate<FModelSceneGraphInputs> PreTranslucency; // 必要な線形深度の変換後、半透明を合成する前。
	TRenderPassDelegate<FModelSceneGraphInputs> PreComposite; // 半透明を含む色が完成した後、画面へ貼る前。
	TRenderPassDelegate<FModelSceneGraphInputs> PostView; // ビューの最後。画面に合成する場合はその直後。
};
