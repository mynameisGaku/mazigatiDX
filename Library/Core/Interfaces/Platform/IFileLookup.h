// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/String.h"

// ファイルの探索に必要な場所と存在の問い合わせ。パスは UTF-8 で受け渡す。
class IFileLookup
{
public:
	// ファイルが存在する場合だけ真。ディレクトリや確認できない場所は偽。
	virtual bool FileExists( const FString& Path ) const = 0;
	// ディレクトリが存在する場合だけ真。ファイルや確認できない場所は偽。
	virtual bool DirectoryExists( const FString& Path ) const = 0;
	// 実行ファイル名を含む絶対パス。取得できなければ空文字列。
	virtual FString GetExecutablePath() const = 0;
	// 相対パスの基準になる作業ディレクトリ。取得できなければ空文字列。
	virtual FString GetWorkingDirectory() const = 0;
	// 作業ディレクトリを基準に絶対パスにする。解決できなければ元の文字列を返す。
	virtual FString GetFullPath( const FString& Path ) const = 0;

protected:
	// 呼び出し側は実装を借りるだけで、窓口からは破棄しない。
	~IFileLookup() = default;
};
