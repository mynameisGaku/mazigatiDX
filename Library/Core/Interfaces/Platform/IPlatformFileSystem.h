// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/File/FileTime.h"
#include "Library/Core/Interfaces/Platform/IFileLookup.h"
#include "Library/Core/Types/Callable.h"

// OS が受け持つファイルとディレクトリの操作。起動前後も複数スレッドから呼び出せる実装を使う。
class IPlatformFileSystem : public IFileLookup
{
public:
	// 直下の項目の名前と、ディレクトリなら真を受け取る。名前はその場でのみ参照できる。
	using FEntryVisitor = TCallable<void( const FString&, bool )>;

	// 親を含めて作成する。既存の場合も成功、空の指定や作成の失敗は偽。
	virtual bool EnsureDirectory( const FString& Path ) const = 0;
	// 別の場所を指すリンクを除くディレクトリなら真。属性を読めなければ偽。
	virtual bool IsDirectDirectory( const FString& Path ) const = 0;
	// OS のファイル管理画面でフォルダーを開く。bSelectFile が真なら親を開いてファイルを選ぶ。対象がない場合や起動失敗時は偽。
	virtual bool ShowInFileManager( const FString& Path, bool bSelectFile ) const = 0;
	// 新規ファイルだけに UTF-8 本文を書く。同名の項目がある場合や書き込み失敗は偽。
	virtual bool WriteNewText( const FString& Path, const FString& Text ) const = 0;
	// ワイルドカードに一致する直下の項目を同期的に通知する。見つからない場合は何も通知せず、通知先を保持しない。
	virtual void VisitDirectory( const FString& Directory, const FString& Pattern, const FEntryVisitor& Visit ) const = 0;
	// ファイルの大きさをバイト数で返す。ディレクトリや取得失敗は -1。
	virtual int64 GetFileSize( const FString& Path ) const = 0;
	// 更新の現地時刻を返す。失敗時は OutTime を変更しない。
	virtual bool GetLastWriteTime( const FString& Path, FFileTime& OutTime ) const = 0;
	// 現地の現在時刻を返す。取得できなければ各項目はゼロ。
	virtual FFileTime GetCurrentLocalTime() const = 0;
	// 移動先が存在する場合や移動できない場合は偽を返す。
	virtual bool RenameFile( const FString& From, const FString& To ) const = 0;
	// 移動先の置き換えを許し、書き込みを終えてから戻る。移動失敗は偽。
	virtual bool OverwriteFile( const FString& From, const FString& To ) const = 0;
	// 指定したファイルを削除する。存在しない場合や削除できない場合は偽。
	virtual bool RemoveFile( const FString& Path ) const = 0;

protected:
	// OS 側に所有を残し、静的な実装に終了処理を要求しない。
	~IPlatformFileSystem() = default;
};

namespace NFileSystem
{
	// 対象 OS のビルドに一つだけ定義する。プロセスを通して有効で、実行中に交換しない。
	const IPlatformFileSystem& GetPlatformFileSystem();
}
