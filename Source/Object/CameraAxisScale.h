// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"
#include "CameraAxisScale.generated.h"

// マウス感度に掛ける倍率。片方をゼロにするとその軸だけ固定する。
GXSTRUCT( DisplayName="軸ごとの倍率" )
struct FCameraAxisScale
{
	GXGENERATED_BODY()

	GXPROPERTY( Min=0, Max=10, Step=0.01, DisplayName="左右" )
	float32 Horizontal = 1.0f; // 水平回転の倍率。

	GXPROPERTY( Min=0, Max=10, Step=0.01, DisplayName="上下" )
	float32 Vertical = 1.0f; // 垂直回転の倍率。
};
