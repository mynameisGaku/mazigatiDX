// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/World/Definition/WorldDefinition.h"

// ゲームのビルド時に公開された編集項目。既定値は型とメンバー名も持つ。
struct FWorldClassProperty
{
	FWorldProp Default; // この配置に指定がないときの値。
	float64 Min = 0.0; // 整数または小数で許す下限。
	float64 Max = 0.0; // 整数または小数で許す上限。
};
