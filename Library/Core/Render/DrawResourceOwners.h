// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Memory/SharedPtr.h"

// 命令を複写するときに一緒に保持する参照。実行側から中身には触れない。
struct FDrawResourceOwners
{
	TArray<TSharedPtr<const uint8>> References; // 末尾から取り消せるように記録順に追加する。
};
