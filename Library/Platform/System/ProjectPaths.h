// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/String.h"

//=============================================================================
// FProjectPaths
//   プロジェクトの「保存する物」の置き場所を、1 か所で決めるクラス。ログ・スクリーンショット・セーブデータ・プロファイラーの書き出し・
//   コンソールの履歴などが、バラバラに "Saved" を組み立てないように、ここから受け取る。
//   プロジェクトのルートを渡せるので、検査では一時フォルダを基準にして、本物の Saved を触らずに確かめられる。
//
//   FProjectPaths Paths;                                             // 既定: NFileSystem::FindProjectRoot()
//   const FString Logs = Paths.GetLogsDirectory();                   // <ルート>/Saved/Logs
//   FProjectPaths Test( "C:/Temp/Run1" );                           // 検査用に、別のルートを基準にする
//
//   - Get で始まる関数はパスだけを返す。CreatePendingFile はファイルも作る。
//   - 区切りは '/'
//=============================================================================
class FProjectPaths
{
public:
	// プロジェクトのルートは NFileSystem::FindProjectRoot()（Config フォルダがあるフォルダ。見つからなければ作業ディレクトリ）
	FProjectPaths();

	explicit FProjectPaths( const FString& InProjectRoot );

	const FString& GetProjectRoot() const
	{
		return ProjectRoot;
	}

	// <ルート>/Config
	FString GetConfigDirectory() const;
	// プロジェクト内で再生成できるファイルを置く。ディレクトリの作成は呼び出し側で行う。
	FString GetIntermediateDirectory() const;
	// 開発用の実行ファイルを生成したプロジェクトを探す。配布先や任意の場所では空を返す。
	static FString GetBuildProjectRoot();
	// 設定やセーブの置換前に Intermediate に一時ファイルを新規作成する。失敗時は空、成功時の後始末は呼び出し側が行う。
	static FString CreatePendingFile( const FString& Destination, const FString& Text = FString() );
	// このルートの Intermediate に本文を新規作成する。失敗時は空。移動または削除は呼び出し側が行う。
	FString CreateIntermediateFile( const FString& Text ) const;
	// <ルート>/Saved（保存する物の親）
	FString GetSavedDirectory() const;
	// <ルート>/Saved/Logs
	FString GetLogsDirectory() const;
	// <ルート>/Saved/Crashes（クラッシュ報告と、ダンプ）
	FString GetCrashesDirectory() const;
	// <ルート>/Saved/Screenshots
	FString GetScreenshotsDirectory() const;
	// <ルート>/Saved/SaveGames（CSaveGameStorage の既定の置き場所）
	FString GetSaveGamesDirectory() const;
	// <ルート>/Saved/Profiler
	FString GetProfilerDirectory() const;
	// <ルート>/Saved/ConsoleHistory.txt
	FString GetConsoleHistoryFile() const;

private:
	FString ProjectRoot;
};
