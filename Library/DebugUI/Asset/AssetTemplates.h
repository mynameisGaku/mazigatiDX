// SPDX-License-Identifier: MIT
#pragma once

#include "Library/DebugUI/Asset/AssetBrowser.h"

namespace NAssetTemplates
{
	// 指定した種類の新規アセットを、既存のエディターで開ける UTF-8 の JSON にする。
	// 作成できない種類なら OutText を空にして false を返す。ファイルには書き込まない。
	bool Build( EAssetBrowserKind Kind, FString& OutText );
}
