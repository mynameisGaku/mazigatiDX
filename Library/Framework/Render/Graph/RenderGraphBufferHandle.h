// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// 計算パスだけに渡す作業領域。GPU 番号とは別で、宣言したグラフを Reset するまで有効。
struct FRenderGraphBufferHandle
{
	uint64 Value = 0; // 実体を共有していても用途ごとに異なる番号。

	// 宣言が成功したかを返す。所属するグラフはパスの登録時に検査する。
	constexpr bool IsValid() const { return Value != 0; }
};
