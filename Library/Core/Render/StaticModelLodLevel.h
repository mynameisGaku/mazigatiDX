// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Render/StaticModelDrawView.h"

// 一つの下位段に対応する不変形状と、画面上でその段に切り替える大きさ。
struct FStaticModelLodLevel
{
	float32 BelowScreenHeight = 0.0f; // 投影した大きさがこの画面高さ比を厳密に下回ると選べる。
	FStaticModelDrawView View; // この段の形状・材質・画像を保持する。さらに下位の段は持たない。

	// 個体や元の登録を解放した後も、この段だけで固定形状を描けるか確認する。
	bool IsOwnedRigidView() const { return View.bRigidSharedGeometry && !View.SkinVertices && !View.BoneMatrices && View.NumBones == 0 && !View.LodLevels && View.HasOwnedGeometry(); }
};
