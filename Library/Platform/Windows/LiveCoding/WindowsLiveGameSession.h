// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Platform/ILiveGameSession.h"

class FString;

// 同じ Windows セッションのゲームとエディターの間で、数値だけを交換する。
class CWindowsLiveGameSession final : public ILiveGameSession
{
public:
	// ゲームの受付を始める。エディター側なら既存のゲームに一回だけコンパイルを要求する。
	bool Open( const FString& ProjectRoot, bool bGame, bool* bGameFound );
	// 共有領域の所有権は複製せず、最後の利用者が閉じたときに解放する。
	CWindowsLiveGameSession() = default;
	CWindowsLiveGameSession( const CWindowsLiveGameSession& ) = delete;
	CWindowsLiveGameSession& operator=( const CWindowsLiveGameSession& ) = delete;
	// 応答を待っている相手に切断を知らせてから、共有領域を解放する。
	~CWindowsLiveGameSession() override;
	// ゲームスレッドで届いた要求を引き取る。
	bool TakeRequest() override;
	// 実行するファイル名やパスを受け付けず、ビルド番号と結果だけを返す。
	void Report( int64 BuildId, int32 Result ) override;
	// 未完了でも表示するログの番号を取得できる。
	bool Poll( int64& BuildId, int32& Result ) override;

private:
	struct FShared; // 両方のプロセスが参照する数値。
	void* Mapping = nullptr; // OS が管理する共有領域。
	void* RequestSlot = nullptr; // 要求側だけが持つ。異常終了しても OS が次の要求へ解放する。
	void* GameProcess = nullptr; // ゲームが応答せずに終了したことを検出する。
	FShared* Shared = nullptr; // このプロセス内での参照先。
	bool bOwner = false; // ゲームだけが要求の受け取りと結果の発行を行う。
	bool bRequested = false; // 自分が送った要求だけを終了時に解除する。
};
