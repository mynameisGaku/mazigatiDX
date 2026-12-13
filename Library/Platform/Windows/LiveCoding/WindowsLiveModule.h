// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Platform/ILiveModule.h"

// Windows のビルドプロセス、読み込んだ DLL、ソースの変更通知を管理する。
class CWindowsLiveModule final : public ILiveModule
{
public:
	// プロセスも DLL も持たずに開始する。
	CWindowsLiveModule() = default;
	// ビルドの終了を待たず、所有するハンドルを解放する。
	~CWindowsLiveModule() override;
	// 同じプロセスや DLL の所有を複製しない。
	CWindowsLiveModule( const CWindowsLiveModule& ) = delete;
	// 他の所有者のハンドルを引き継がない。
	CWindowsLiveModule& operator=( const CWindowsLiveModule& ) = delete;

	// 作成済みの出力先へ非同期でビルドする。パスが相対指定、実行中、起動失敗なら偽。
	bool StartBuild( const FString& ScriptPath, const FString& ProjectRoot, const FString& OutputDirectory ) override;
	// 完了時に真を返し、終了コードが 0 なら成功を記録する。未起動・実行中なら偽。
	bool PollBuild( bool& bSuccess ) override;
	// 指定された絶対パスの DLL を一つ開く。既に保持中または読み込みに失敗した場合は偽。
	bool Load( const FString& AbsoluteDllPath ) override;
	// DLL の関数を名前で探し、見つからなければ null を返す。解放後は使用不可。
	void* FindExport( const char* Name ) const override;
	// 読み込んだ DLL の参照を手放す。
	void Unload() override;
	// 指定した絶対パス以下の変更を監視する。監視中や開始に失敗した場合は偽。
	bool Watch( const FString& Directory ) override;
	// 待たずに変更の有無を調べる。監視失敗時は監視を終了し、エラー番号を残す。
	bool PollChange() override;
	// ビルド、読み込み、監視の直近の Windows エラー番号。正常時は 0。
	uint32 GetLastErrorCode() const override { return LastErrorCode; }

private:
	void* Process = nullptr; // 完了確認まで保持するビルドプロセス。
	void* Module = nullptr; // 読み込みに成功した DLL。
	void* Notification = nullptr; // ソースの変更を知らせるハンドル。監視していない場合は空。
	uint32 LastErrorCode = 0; // 呼び出し元が診断を記録するための番号。
};
