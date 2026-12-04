// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// computeプログラムが画像を標本化するときの補間。
enum class EComputeSamplerFilter : uint8
{
	Point, // 最も近い画素をそのまま返す。整数画像はこれだけを使える。
	Linear, // 近い画素を線形に混ぜる。
};

// 範囲外の座標の扱い。
enum class EComputeSamplerAddress : uint8
{
	Clamp, // 端の画素に固定する。
	Wrap, // 反対側から繰り返す。
	ZeroBorder, // 範囲外は0（透明な黒、整数では0）にする。
};

// プログラムが使うsamplerの場所と設定。プログラムに固定され、dispatchでは渡さない。
struct FComputeSamplerSlot
{
	// シェーダーのsレジスタ番号（space 0）。
	uint32 Binding = 0;
	// 画素の補間。
	EComputeSamplerFilter Filter = EComputeSamplerFilter::Point;
	// 範囲外の座標の扱い。三軸に共通。
	EComputeSamplerAddress Address = EComputeSamplerAddress::Clamp;
};
