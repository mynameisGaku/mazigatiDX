// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Map.h"
#include "Library/Framework/Material/MaterialGraph.h"

//=============================================================================
// ノードの値の型と、線をつなげるかの判断（マテリアルエディタ）。
//   コンパイルの結果には、出力へつながっていないノードの型が無い。編集中のどのノードも色分けするため、グラフだけから求める。
//   型の規則は MaterialGraphCompilerNodes.cpp と同じ。片方を変えたら、もう片方も変える。
//=============================================================================
namespace NMaterialLink
{
	// すべてのノードの、値の型（ノードの番号 → 型）
	TMap<int32, EMaterialValueType> ResolveTypes( const FMaterialGraph& Graph );
	// NodeId の値を計算するのに使うノードの番号（NodeId 自身を含む）。ここに含まれるノードへつなぐと、輪になる
	TArray<int32> CollectSources( const FMaterialGraph& Graph, int32 NodeId );
	// 型 Source の値を、ピンへつなげない理由。つなげるなら nullptr。文字列は表示中の言語
	const char* GetRefusal( EMaterialValueType Source, EMaterialPinExpect Expect );
	const char* GetRefusal( EMaterialValueType Source, EMaterialValueType Output );
}
