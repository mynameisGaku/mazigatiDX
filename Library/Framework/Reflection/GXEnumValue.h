// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/String.h"

// 列挙型の選択肢。宣言の並びと保存する数値は独立に扱う。
struct FGXEnumValue
{
	FString Name; // C++ の列挙子名。
	int32 Value = 0; // ワールドで使用する数値。
	FString DisplayName; // エディターに表示する名前。
};
