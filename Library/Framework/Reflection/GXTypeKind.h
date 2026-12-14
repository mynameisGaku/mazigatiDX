// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// ヘッダーで公開した宣言の種類。
enum class EGXTypeKind : uint8
{
	Class, // 継承元とメンバーを持つクラス。
	Struct, // ほかの型のメンバーにも置ける値の集まり。
	Enum, // 名前と整数値の対応表。
};
