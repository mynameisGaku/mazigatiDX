// SPDX-License-Identifier: MIT
#pragma once

#include "RenderPassDelegate.h"
#include "Library/Framework/Subsystem/AppSubsystem.h"

// アプリ内のモデルビューに共通する描画パスの拡張口。ゲームスレッドで登録と解除を行う。
class CRenderPassSubsystem final : public CAppSubsystem
{
public:
	// ライト準備後。区画別の一覧を使う方式では一覧が書き込み済み。
	CRenderPassDelegate& GetPostLightsDelegate() { return PostLights; }
	// 深度先行描画の直後。先行描画がある場合だけ呼ぶ。
	CRenderPassDelegate& GetPostDepthPrepassDelegate() { return PostDepthPrepass; }
	// 面情報を書いた直後。Deferred 系だけで呼ぶ。
	CRenderPassDelegate& GetPostGBufferDelegate() { return PostGBuffer; }
	// 通常材質と特殊材質の不透明描画後。
	CRenderPassDelegate& GetPostOpaqueRenderDelegate() { return PostOpaqueRender; }
	// 必要な線形深度の変換後、半透明を合成する前。
	CRenderPassDelegate& GetPreTranslucencyDelegate() { return PreTranslucency; }
	// 半透明を含む色が完成した後、画面へ貼る前。
	CRenderPassDelegate& GetPreCompositeDelegate() { return PreComposite; }
	// ビューの最後。画面に合成する場合はその直後。
	CRenderPassDelegate& GetPostRenderDelegateEx() { return PostRender; }
	// 受け手がいなければ通常の描画でグラフ構築を省略できる。
	bool HasBindings() const;
	// アプリ終了時に保持していた処理をすべて外す。
	void Deinitialize() override;

private:
	CRenderPassDelegate PostLights; // ライト準備後。区画別の一覧を使う方式では一覧が書き込み済み。
	CRenderPassDelegate PostDepthPrepass; // 深度先行描画の直後。先行描画がある場合だけ呼ぶ。
	CRenderPassDelegate PostGBuffer; // 面情報を書いた直後。Deferred 系だけで呼ぶ。
	CRenderPassDelegate PostOpaqueRender; // 通常材質と特殊材質の不透明描画後。
	CRenderPassDelegate PreTranslucency; // 必要な線形深度の変換後、半透明を合成する前。
	CRenderPassDelegate PreComposite; // 半透明を含む色が完成した後、画面へ貼る前。
	CRenderPassDelegate PostRender; // ビューの最後。画面に合成する場合はその直後。
};
