// SPDX-License-Identifier: MIT
#pragma once

#include "SceneRenderInputs.h"

class CRenderPassSubsystem;

// 主ビューの組み立て中だけ借りる。入れ子の別ビューや撮影には自動で引き継がない。
struct FSceneViewContext
{
	FSceneRenderInputs Inputs; // シーンと最終出力の寸法。
	CRenderPassSubsystem& Extensions; // ゲームスレッドの登録先。
	bool bStarted = false; // 失敗して元の描画へ戻る場合も、通知を重複させない。
	bool bSucceeded = true; // 拡張の失敗を最終合成後に呼び出し元へ伝える。
};
