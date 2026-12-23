// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/String.h"

struct FParticleIssue;

namespace NDebugUI
{
	// 検証や読み込みの警告を、画面に出す文にする。日本語では、保存形式の項目名を、設定欄の名前に置き換える。
	// 表にない文は、そのまま返す。英語の画面では何も変えない。
	FString GetEffectIssueText( const FString& Message );
	FString GetEffectIssueText( const FParticleIssue& Issue );
}
