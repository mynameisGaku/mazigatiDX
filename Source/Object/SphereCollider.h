// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"
#include "SphereCollider.generated.h"

// 親クラスが持つ球の設定。配置ごとの値を、物理部品の生成と編集画面の輪郭表示で共有する。
GXSTRUCT( DisplayName="球コリジョン" )
struct FSphereCollider
{
	GXGENERATED_BODY()

	GXPROPERTY( Default=0.3, Min=0.01, Max=100, DisplayName="半径" )
	float32 Radius; // 拡大前の半径をメートルで保持する。

	GXPROPERTY( DisplayName="CCD を使用" )
	bool bContinuousCollision = false; // 高速移動時に前の位置からの経路も調べる。
};
