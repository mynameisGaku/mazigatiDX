// SPDX-License-Identifier: MIT
#pragma once

// 一回の呼び出しに限り有効な値。実行操作で位置を変更する場合だけ、反映を要求する。
struct FLiveModuleFrame
{
	static constexpr unsigned Version = 1; // 既存のエディター用呼び出し規約。
	static constexpr const char* EntryPoint = "GetLiveModuleAPI"; // 起動時に探す関数。
	static constexpr const char* Migration = "MigrateLiveModuleState"; // 状態の版を変更するときの任意の変換関数。
	float DeltaSeconds = 0.0f; // 前の更新からの秒数。
	int SelectedId = -1; // 選択なしは負の番号。
	float Position[3] = {}; // 選択物の親に対する位置（メートル）。
	bool bRun = false; // ユーザーがツールを実行したときだけ真。
	bool bApplyPosition = false; // 編集を一つの変更として記録する場合に真。
	char Status[128] = {}; // 表示する短い UTF-8 文字列。末尾にゼロを置く。
};
