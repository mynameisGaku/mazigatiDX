// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// 読み込み済みの固定モデルを、指定した画面高さの割合より小さく映るときの下位段にする。
struct FStaticModelLodBinding
{
	static constexpr int32 MaxLevels = 7; // 基準の形状に追加できる下位段の数。
	int32 Handle = -1; // 基準モデルと同じバックエンドに登録した下位形状の番号。
	float32 BelowScreenHeight = 0.0f; // この割合を下回ると選択できる。1 は画面の高さ全体。
};
