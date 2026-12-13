// SPDX-License-Identifier: MIT
#pragma once

struct FAssetToolsState;
struct FConsoleWindowState;
class CEditorLiveCoding;

namespace NEditorWorkspace
{
	// エディター専用の配色と余白を現在の ImGui に設定する。画面なしの起動では何もしない。
	void ApplyStyle();
	// 下部の操作欄と各ツールの配置先を作る。初回と復元時だけ分割し、コンソールを操作したら真。
	bool Draw( FAssetToolsState& Tools, bool bReset, FConsoleWindowState& Console, bool& bShowLog, CEditorLiveCoding& LiveCoding );
}
