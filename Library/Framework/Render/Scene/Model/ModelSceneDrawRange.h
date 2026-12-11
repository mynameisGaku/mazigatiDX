// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/CollectionCommon.h"

// 一つのビューが同じ深度・合成の設定で描く、固定モデルの選択段の全部または一つの材質範囲。
struct FModelSceneDrawRange
{
	int32 ModelIndex = INDEX_NONE; // 入力命令順の配置番号。
	int32 SectionIndex = INDEX_NONE; // 選択段での材質範囲番号。未指定はその段の全体。
	float32 SortDepth = 0.0f; // カメラの前向きに測った奥行き。不透明範囲では使用しない。
};
