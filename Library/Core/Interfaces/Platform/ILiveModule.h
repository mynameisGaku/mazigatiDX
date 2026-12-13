// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

class FString;

// ゲームスレッドから一世代のビルドと読み込み、またはソースの変更監視を行う窓口。
class ILiveModule
{
public:
	// 読み込んだコード、ビルドの確認用資源、変更の監視を解放する。
	virtual ~ILiveModule() = default;
	// ゲームクラスのみ実行ファイルも渡す。相対パス、実行中、起動失敗なら偽。
	virtual bool StartBuild( const FString& ScriptPath, const FString& ProjectRoot, const FString& OutputDirectory, const FString* GameExecutable = nullptr ) = 0;
	// 完了時に真を返し、終了コードが 0 なら成功を記録する。未起動・実行中なら偽。
	virtual bool PollBuild( bool& bSuccess ) = 0;
	// 指定された絶対パスの DLL を一つ開く。既に保持中または読み込みに失敗した場合は偽。
	virtual bool Load( const FString& AbsoluteDllPath ) = 0;
	// DLL の関数を名前で探し、見つからなければ null を返す。解放後は使用不可。
	virtual void* FindExport( const char* Name ) const = 0;
	// 読み込んだ DLL の参照を手放す。
	virtual void Unload() = 0;
	// 指定した絶対パス以下の変更を監視する。監視中や開始に失敗した場合は偽。
	virtual bool Watch( const FString& Directory ) = 0;
	// 監視先からの相対パスを受け取り、ビルドに関係するファイルだけを選ぶ。
	using FSourceFilter = bool ( * )( const FString& RelativePath );
	// 待たずに対象の変更を調べる。監視失敗時は監視を終了し、エラー番号を残す。
	virtual bool PollChange( FSourceFilter Filter ) = 0;
	// ビルド、読み込み、監視の直近の OS エラー番号。正常時は 0。
	virtual uint32 GetLastErrorCode() const = 0;
};
