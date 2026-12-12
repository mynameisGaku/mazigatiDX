// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/TypeDefinition.h"

struct FDrawResourceOwners;
class FShaderMeshSnapshot;
class FModelPoseSnapshot;

// 描画バッファを所有せずに参照する。呼び出し側は使用が終わるまで元バッファを保持する。
struct FDrawSpan
{
	// 読み取り専用の32bit値（1 word）の列。
	const uint32* Words = nullptr;
	// Wordsに含まれる32bit word数。
	int32 NumWords = 0;
	// この範囲のSharedShaderMesh3Dが参照する不変形状。呼び出し中だけ借りる。
	const FShaderMeshSnapshot* ShaderMesh = nullptr;
	// この範囲のModelPoseSnapshot3Dが参照する不変姿勢。呼び出し中だけ借りる。
	const FModelPoseSnapshot* ModelPose = nullptr;
	// 借用中の資源。後で再生するためにワードを複写する側は、この参照も複写する。
	const FDrawResourceOwners* Resources = nullptr;
};
