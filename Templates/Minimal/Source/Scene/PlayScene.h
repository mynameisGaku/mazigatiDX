// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Scene/Scene.h"

//=============================================================================
// CPlayScene
//   遊ぶ画面。プレイヤーを 1 つ置いて、Esc でタイトルへ戻る。
//   ゲームの中身（敵・ステージ・UI など）は、ここにオブジェクトを足して作る。
//=============================================================================
class CPlayScene : public CScene
{
	friend struct ::FLiveGameClass; // 公開範囲を変えずに更新と描画を登録する。

protected:
	// 生成と所有は実行中の本体が担当する。
	void OnEnter() override;
	// 入力があれば次のシーンへの切り替えを予約する。
	void OnTick( float32 DeltaTime ) override;
	// シーン内の物体より手前に案内を描く。
	void OnDraw() override;

private:
	bool bWorldPlay = false; // ワールドを指定した場合は見本専用の表示と入力を省く。
};
