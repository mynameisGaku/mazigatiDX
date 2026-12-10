// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/TypeDefinition.h"

// 連続した三角形の分け方と、元の形状が示す詳細度を指定する。描画 API の能力に応じて設定を選べる。
struct FStaticModelMeshletBuildSettings
{
	uint32 MaxVertices = 64; // 1 まとまりが参照できる異なる頂点の上限。
	uint32 MaxTriangles = 126; // 1 まとまりに入る三角形の上限。
	uint32 LodIndex = 0; // 入力が表す詳細度の段。元の形状は 0。
	uint64 MaxBytes = 64ull * 1024 * 1024; // 完成する配列の容量に使えるバイト数。
};
