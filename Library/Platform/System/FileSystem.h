// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/Optional.h"
#include "Library/Core/File/FileTime.h"
#include "Library/Core/Interfaces/Platform/IFileLookup.h"

namespace NFileSystem
{
	// 指定したファイルが存在すれば真。ディレクトリや確認失敗は偽。
	bool FileExists( const FString& Path );
	// 指定したディレクトリが存在すれば真。ファイルや確認失敗は偽。
	bool DirectoryExists( const FString& Path );

	// 実行ファイルがあるフォルダ。取得できなければ空文字列。
	FString GetExecutableDirectory();
	// 実行ファイル名から拡張子を除いたもの。取得できなければ "game"。
	FString GetExecutableName();
	// 作業ディレクトリの絶対パス。取得できなければ空文字列。
	FString GetWorkingDirectory();
	// 絶対パスにする。解決できなければそのまま返す。
	FString GetFullPath( const FString& Path );

	// 絶対パスならそのまま確認する。相対パスなら作業ディレクトリ、実行ファイルのフォルダ、
	// その親を MaxParentLevels 階層上まで順に探す。見つからなければ未設定。
	TOptional<FString> FindFile( const FString& RelativePath, int32 MaxParentLevels = 4 );
	// 同じ順にディレクトリを探す。見つからなければ未設定。
	TOptional<FString> FindDirectory( const FString& RelativePath, int32 MaxParentLevels = 4 );
	// Config フォルダのある場所を返す。見つからなければ作業ディレクトリ。
	FString FindProjectRoot();

	// 呼び出し中だけ Files を借りて同じ順にファイルを探す。見つからなければ未設定。
	TOptional<FString> FindFile( const IFileLookup& Files, const FString& RelativePath, int32 MaxParentLevels = 4 );
	// Files のディレクトリを探す。見つからなければ未設定。
	TOptional<FString> FindDirectory( const IFileLookup& Files, const FString& RelativePath, int32 MaxParentLevels = 4 );
	// Files の Config フォルダの親を返す。見つからなければ Files の作業ディレクトリ。
	FString FindProjectRoot( const IFileLookup& Files );

	// 途中の階層も作る。既にあるか作成できれば真、空の指定や作成の失敗は偽。
	bool EnsureDirectory( const FString& Path );
	// ワイルドカードに一致した直下のファイル名だけを返す。列挙できなければ空。
	TArray<FString> ListFiles( const FString& Directory, const FString& Pattern );
	// 拡張子（".png" など）を大文字小文字を区別せず照合し、下層を含む相対パスを '/' 区切りで返す。
	// Extensions が空なら全ファイルを対象にする。列挙できないフォルダは省く。
	TArray<FString> ListFilesRecursive( const FString& Directory, const TArray<FString>& Extensions );
	// ファイルの大きさ（バイト）。取得できなければ -1。
	int64 GetFileSize( const FString& Path );
	// 更新の現地時刻を返す。失敗時は OutTime を変更しない。
	bool GetLastWriteTime( const FString& Path, FFileTime& OutTime );
	// 現地の現在時刻を返す。取得できなければ各項目はゼロ。
	FFileTime GetCurrentLocalTime();
	// 移動・改名する。移動先が既にある場合や移動の失敗は偽。
	bool RenameFile( const FString& From, const FString& To );
	// 移動先の置き換えを許し、書き込みを終えてから戻る。移動失敗は偽。
	bool OverwriteFile( const FString& From, const FString& To );
	// 指定したファイルを削除する。存在しない場合や削除できない場合は偽。
	bool RemoveFile( const FString& Path );
}
