// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Render/StaticModelMeshlet.h"
#include "Library/Core/Render/StaticModelMeshletBuildSettings.h"

// 1 つの静的モデルの三角形の分割を保持する。頂点属性は元のモデルの頂点を参照する。
struct FStaticModelMeshletData
{
	static constexpr uint32 FormatVersion = 2; // 分割・境界の意味や、保持する添字の表現が変わるときに進める。

	FStaticModelMeshletBuildSettings Settings; // 同じ分割を再現するために使った設定。
	TArray<FStaticModelMeshlet> Meshlets; // 元の材質範囲と三角形の順に並ぶまとまり。
	TArray<uint32> VertexReferences; // まとまり内の頂点番号から元の頂点番号へ戻す表。
	TArray<uint16> LocalIndices; // 元の添字列と同じ位置にある、各まとまり内の頂点番号。

	// 配列が保持している容量をバイトで返す。この構造体自身と元のモデルは含めない。
	uint64 GetAllocatedBytes() const
	{
		return static_cast<uint64>( Meshlets.Max() ) * sizeof( FStaticModelMeshlet ) + static_cast<uint64>( VertexReferences.Max() ) * sizeof( uint32 ) + static_cast<uint64>( LocalIndices.Max() ) * sizeof( uint16 );
	}
};
