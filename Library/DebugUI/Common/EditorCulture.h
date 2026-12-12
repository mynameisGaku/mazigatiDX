// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Console/ConsoleRegistry.h"

namespace NEditorCulture
{
	// ゲームスレッドで表示言語を変更する。ja と en 以外は現在値を保ち偽を返す。
	bool Set( const FString& Language );
	// 現在の言語を ja または en で返す。
	const char* Get();
	// 表示文字列を選ぶ。ウィンドウの識別子やアセット内部の名前には使わない。
	const char* Text( const char* Japanese, const char* English );
	// 指定のコンソールだけに言語の照会・切り替えを追加する。戻り値を破棄すると登録を解除する。
	TArray<FConsoleRegistration> RegisterCommands( FConsoleRegistry& Registry );
}
