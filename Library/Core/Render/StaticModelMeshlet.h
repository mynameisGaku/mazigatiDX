// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/TypeDefinition.h"

// 元のモデルの三角形を、同じ材質の連続した範囲として参照する。GPU の命令や資源番号は持たない。
struct FStaticModelMeshlet
{
	uint32 FirstIndex = 0; // 元の添字列と、まとまり内の頂点番号の列に共通する先頭。
	uint32 NumIndices = 0; // 3 の倍数の添字数。三角形の面の向きと並びは元のモデルと同じ。
	uint32 FirstVertexReference = 0; // 元の頂点番号へ戻す参照列の先頭。
	uint32 NumVertexReferences = 0; // このまとまりが使う異なる頂点の数。
	int32 SectionIndex = -1; // 元の材質範囲の番号。材質が同じ別の範囲とも分けて保持する。
	int32 MaterialIndex = -1; // 材質番号。元の状態が不明なら -1。
	uint32 LodIndex = 0; // この形状の詳細度の段。元の形状は 0。
	float32 BoundsCenter[3] = {}; // モデルの座標系で、参照するすべての頂点を包む球の中心。
	float32 BoundsRadius = 0.0f; // 球の中心から最も遠い参照頂点まで届く半径。
	float32 ConeAxis[3] = {}; // 面の幾何法線を包む円錐の中心方向。使う側で単位長にそろえる。
	float32 ConeMinDot = 0.0f; // 軸と面法線の内積の下限。これより広い円錐を使えば、すべての面法線を含む。
	float32 MinTriangleDoubleArea = 0.0f; // 三角形の面積の 2 倍の下限。画面上で丸めても面の向きが保たれるかの判定に使う。
	bool bHasNormalCone = false; // 有効な片面材質で、すべての面の法線が正の内積を持つ円錐を求められた。
};
