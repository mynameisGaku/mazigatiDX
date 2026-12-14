// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/String.h"

// ImGui の文脈を持つプラットフォームが、レイアウトの保存先を文脈の破棄まで保持する。
class CImGuiLayoutSettings
{
public:
	// 文脈の初期化後、最初のフレームより前に呼ぶ。保存無効時は既存の配置も読み込まない。
	void Initialize( bool bSaveIni );

private:
	FString Filename; // ImGuiIO が文字列をコピーせず参照するため、初期化後に変更しない。
};
