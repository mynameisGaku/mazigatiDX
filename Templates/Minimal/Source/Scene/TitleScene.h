// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Scene/Scene.h"

//=============================================================================
// CTitleScene
//   タイトル画面。Enter でゲーム（"Play" シーン）へ進む。
//=============================================================================
class CTitleScene : public CScene
{
	friend struct ::FLiveGameClass; // 公開範囲を変えずに更新と描画を登録する。

protected:
	// 入力があれば次のシーンへの切り替えを予約する。
	void OnTick( float32 DeltaTime ) override;
	// シーン内の物体より手前に案内を描く。
	void OnDraw() override;
};
