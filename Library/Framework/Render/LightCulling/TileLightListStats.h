// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/TypeDefinition.h"

// GPU が生成した一枚のライト一覧から読み取った区画の集計。
struct FTileLightListStats
{
	int32 NumClusters = 0; // 一覧にある全区画の数（タイル数 × 奥行きの層数）。
	int32 NumOverflowedClusters = 0; // 局所光が上限を超え、シェーダーが全局所光を評価する印を持つ区画数。
	int32 MaxLightsPerCluster = 0; // この一覧で一区画に格納できる局所光の上限。
};
