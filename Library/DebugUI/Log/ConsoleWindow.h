#pragma once
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/String.h"
#include "Library/Framework/Console/ConsoleHistory.h"
#include "Library/Framework/Console/ConsoleRegistry.h"
#include "Library/Framework/Console/ConsoleTypes.h"

// 候補の文字列と、元の入力のうち置き換える範囲。
struct FConsoleSuggestion
{
	FString Text;               // 入れる文字列（引用符つきのことがある）
	FString Description;
	int32 ReplaceFrom = 0;      // 入力欄の、この位置から最後までを置き換える
	bool bAppendSpace = true;   // 入れたあとに空白を足す（次の引数を打ち始められるように）
	bool bFromHistory = false;
};

// エディターの入力欄とコンソールで共有する入力、候補、履歴。フォーカスは欄ごとに扱う。
struct FConsoleWindowState
{
	FConsoleRegistry* Registry = nullptr;
	FConsoleBuffer* Output = nullptr;
	FConsoleHistory* History = nullptr;

	char Input[2048] = {};          // UTF-8
	char Filter[128] = {};          // 出力の絞り込み
	bool bFocusInput = true;        // 次のフレームで、入力欄にフォーカスを移す（開いたとき・実行したあと）
	bool bInputWasActive = false;   // 前のフレームで、入力欄が使われていたか（Esc を、こちらで処理するため）
	int32 InputGeneration = 0;      // 入力欄の中身を外から入れ替えるたびに増やす（入力欄の ID を変えて、バッファから読み直させる）
	bool bHistoryLoaded = false;
	bool bFocusCommandLine = false; // ステータスバーの入力欄にフォーカスを戻す。
	bool bChoosingCommand = false; // 候補をクリックし、ボタンを離すまで表示を保つ。
	bool bCommandLineWasActive = false; // 直前にステータスバーへ入力していたか。
	FString SuggestionInput; // 候補の移動中も文字を置き換える前の行を保持する。

	// 予測変換
	FString LastInput;                          // 前のフレームの入力（変わったら、候補を作り直す）
	TArray<FConsoleSuggestion> Suggestions;
	int32 Selected = INDEX_NONE;                // 矢印で選んでいる候補
	bool bDismissed = false;                    // Esc で閉じた（次に入力するまで）
	bool bListAll = false;                      // 入力が空のまま Tab を押した（コマンドの一覧を出す）
	FString ProgrammaticText;                   // こちらで入れ替えた入力（入力欄の編集通知と区別する用）
	FString CommandName;                        // いま入力しているコマンド（使い方の表示用。名前を打ち終えたとき）
	int32 ActiveArg = INDEX_NONE;               // いま入力している引数の番号

	// 出力の表示
	uint64 LastOutputRevision = 0;
	bool bScrollToBottom = true;
};

namespace NDebugUI
{
	// ステータスバーに履歴と補完を備えた一行の入力欄を描く。表示幅は呼び出し側が決める。
	void DrawConsoleCommandLine( FConsoleWindowState& State );

	// ウィンドウを描く（pOpen が false になったら閉じられた）
	void DrawConsoleWindow( FConsoleWindowState& State, bool* pOpen );

	// 1 行を、ウィンドウに入力したときと同じように実行する（入力の表示 "> ..."・実行・履歴への追加）
	EConsoleResult ExecuteInConsole( FConsoleWindowState& State, const FString& Line );

	// 履歴を Saved/ConsoleHistory.txt に保存・読み込み（ウィンドウが最初に描かれるときに読み込む）
	void LoadConsoleHistory( FConsoleWindowState& State );
	void SaveConsoleHistory( FConsoleWindowState& State );
}
