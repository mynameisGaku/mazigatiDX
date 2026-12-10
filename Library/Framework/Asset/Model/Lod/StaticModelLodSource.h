// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Memory/SharedPtr.h"

class CModel;

// 読み込み済みの固定モデルと、この形状へ切り替える画面上の大きさの組。
struct FStaticModelLodSource
{
	TSharedPtr<CModel> Model; // 基準モデルと同じローカル座標で制作した下位段のモデル。
	float32 BelowScreenHeight = 0.0f; // 画面の高さに対する割合。0 より大きく 1 以下、大きな順に渡す。
};
