// SPDX-License-Identifier: MIT
#pragma once

struct FAssetToolsState;
struct FConsoleWindowState;
class CEditorLiveCoding;
class CEditorPlaySession;

namespace NEditorWorkspace
{
	// エディター専用の配色と余白を現在の ImGui に設定する。画面なしの起動では何もしない。
	void ApplyStyle();
	// 編集中のワールドの再生、ツールの配置、下部の操作欄を描く。コンソールの切り替えを要求したら真。
	bool Draw( FAssetToolsState& Tools, bool bReset, FConsoleWindowState& Console, bool& bShowLog, CEditorLiveCoding& LiveCoding, CEditorPlaySession& Play );
}
