// SPDX-License-Identifier: MIT
#pragma once

class CScene;
struct FCamera;
struct FWorldEnvironment;

namespace NWorld
{
	// Spawn の後にゲームスレッドで呼び、入れ子を含む配置物の自動描画を一つのカメラにまとめる。
	// 再度呼ぶと配置物と設定を取り直す。カメラが不正なら現在の表示を維持する。
	void AttachView( CScene& Scene, const FCamera& Camera, const FWorldEnvironment& Environment );
}
