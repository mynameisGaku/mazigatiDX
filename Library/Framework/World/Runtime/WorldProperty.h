// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/World/Definition/WorldDefinition.h"

namespace NWorldProperty
{
	// 編集と生成の両方で型と範囲をそろえる。型の不一致や無効な数値では値を変更せず失敗する。
	bool Normalize( FWorldProp& Value, EWorldPropType Type, float64 Min, float64 Max );
}
