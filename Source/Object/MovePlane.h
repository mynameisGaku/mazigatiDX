// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"
#include "MovePlane.generated.h"

// 矢印キーに割り当てるワールド上の二軸。
GXENUM( DisplayName="移動平面" )
enum class EMovePlane : uint8
{
	XZ = 0 GXUMETA( DisplayName="床面 (XZ)" ), // 右と奥。
	XY = 1 GXUMETA( DisplayName="正面 (XY)" ), // 右と上。
	ZY = 2 GXUMETA( DisplayName="側面 (ZY)" ), // 奥と上。
};
