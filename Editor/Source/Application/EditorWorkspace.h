// SPDX-License-Identifier: MIT
#pragma once
#include "Library/DebugUI/Asset/AssetBrowser.h"

struct FAssetToolsState;
struct FConsoleWindowState;
class CEditorLiveCoding;
class CEditorPlaySession;

// ステータスバーから一時表示する一覧。固定タブの検索条件や選択とは独立している。
struct FContentDrawerState
{
	FAssetBrowserState Browser; // 閉じている間も検索、履歴と選択を保つ。
	bool bOpen = false; // 固定ブラウザーの表示状態には影響しない。
	bool bHeightLoaded = false; // 最初に開くときだけ前回のウィンドウ配置を参照する。
	float32 HeightRatio = 0.33f; // メイン画面に対する高さの割合。
	float32 ResizeStart = 0.0f; // 上辺をつかんだ瞬間の高さ。
	float32 Elapsed = 0.0f; // 開き始めからの経過秒数。
	uint32 ReturnWindow = 0; // キーで閉じたときに操作を戻すウィンドウの識別子。
};

namespace NEditorWorkspace
{
	// エディター専用の配色と余白を現在の ImGui に設定する。画面なしの起動では何もしない。
	void ApplyStyle();
	// 編集中のワールドの再生、ツールの配置、下部の操作欄を描く。コンソールの切り替えを要求したら真。
	bool Draw( FAssetToolsState& Tools, bool bReset, FConsoleWindowState& Console, bool& bShowLog, CEditorLiveCoding& LiveCoding, CEditorPlaySession& Play, FContentDrawerState* Drawer = nullptr );
}
