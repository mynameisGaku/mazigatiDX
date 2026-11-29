// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/Numeric.h"

class FDrawContext;
struct FShaderVertex3D;

//=============================================================================
// NShaderMeshSplit
//   インデックスつきの三角形のリストを、1 つの命令（FDrawContext::PrimitiveIndexedShader3D）に収まる塊に分けて描く。
//   1 つの命令には、大きさの上限がある（65,535 ワード。頂点 88 バイト。格子なら、頂点 2,600 個ほど）。それを超えると、PrimitiveIndexedShader3D は何も描かない。
//   ここでは、三角形の順を保ったまま、塊ごとに使う頂点だけを詰め直して、何回かに分けて記録する（収まるなら 1 回）。地形・水面のような大きな格子を、区画に分けずに描ける
//=============================================================================
namespace NShaderMeshSplit
{
	// 頂点とインデックスの数が、1 つの命令に収まるか
	bool FitsOneCommand( int32 NumVertices, int32 NumIndices );

	// 三角形（EDrawPrimitive::Triangles）を、分けて描く。全部を記録できたら true。数が 3 の倍数でない・インデックスが範囲の外・頂点の数値が有限でないときは、何も記録せず false。
	// OutNumCommands に、記録した命令の数（確かめ・検査用）
	bool DrawTriangles( FDrawContext& Draw, const FShaderVertex3D* Vertices, int32 NumVertices, const uint16* Indices, int32 NumIndices, int32* OutNumCommands = nullptr );
}
