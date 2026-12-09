// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// 共有の Forward メッシュを描く個体 1 つの行列。ForwardMesh.hlsl の並びに合わせ、クリップ座標も CPU で求めて渡す。
struct FForwardMeshInstance
{
	// 1 回の描画に含める上限。転送する行列の領域を一定に抑える。
	static constexpr int32 MaxInstances = 64;

	float32 ClipMatrix[16]; // ローカルからずれ込みのクリップ座標へ。
	float32 World[16]; // ローカルからワールドへ。
	float32 NormalMatrix[16]; // 法線をワールドへ（逆転置）。
};

static_assert( sizeof( FForwardMeshInstance ) == 3 * 16 * sizeof( float32 ), "ForwardMesh.hlsl must read the same three matrices" );
