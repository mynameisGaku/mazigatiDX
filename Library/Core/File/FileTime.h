// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/String.h"
#include "Library/Core/Types/TypeDefinition.h"

// ファイルの更新日時やバックアップ名に使う現地時刻。
struct FFileTime
{
	int32 Year = 0;   // 西暦。
	int32 Month = 0;  // 月（1～12）。
	int32 Day = 0;    // 日（1～31）。
	int32 Hour = 0;   // 時（0～23）。
	int32 Minute = 0; // 分（0～59）。
	int32 Second = 0; // 秒（0～59）。

	// ファイル名に使える「2026-10-16_23-19-14」の形式で返す。
	FString ToFileNameString() const;
};
