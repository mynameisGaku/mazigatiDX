// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/String.h"
#include "Library/Platform/System/PlayProcess.h"

struct FWorldEditorState;

// 編集中のワールドを新しいゲームウィンドウで再生する。ゲームの終了を待たずに編集を続けられる。
class CEditorPlaySession final
{
public:
	// Assets を持つプロジェクトを選ぶ。画面を作らない検査ではゲーム側も同じ条件で起動する。
	void Initialize( const FString& ProjectRoot, bool bHeadless = false );
	// 未保存の変更と視点を複製して実行する。失敗時はワールドに原因を表示する。
	void Start( FWorldEditorState& World );
	// 子の終了を調べ、正常終了と異常終了を区別して次の起動に備える。
	void Tick( FWorldEditorState& World );
	// 準備済みのゲームだけを一時停止する。
	void Pause();
	// 一時停止中のゲームを再開する。
	void Resume();
	// 一時停止を保ったままゲームを一コマ進める。
	void Step();
	// 起動中も取り消せる。ゲームの終了処理は次の更新以降に確認する。
	void Stop();
	// 起動要求から終了を確認するまで真。
	bool IsRunning() const { return Connection.IsValid(); }
	// ゲームでの初期配置が成功し、操作できる状態なら真。
	bool IsReady() const { return Connection && !bStopping && Connection->IsReady() && !Connection->HasFailed(); }
	// ゲームが一時停止を受け付けたら真。
	bool IsPaused() const { return IsReady() && Connection->IsPaused(); }
	// ゲームの終了待ちなら真。
	bool IsStopping() const { return bStopping; }
	// 直前の再生か起動が失敗したら真。
	bool HasFailed() const { return bFailed; }
	// 手動コンパイルの宛先。単体起動のゲームとは区別する。
	FString GetLiveSessionKey() const;

private:
	FString Root; // 選択されたゲームの作業フォルダー。
	TUniquePtr<NPlayProcess::CSession> Connection; // エディター終了時にも自分が開いたゲームだけに停止を通知する。
	bool bWithoutWindow = false; // 画面なし起動を子へ引き継ぐ。
	bool bStopping = false; // 停止を送ってから実際に終了するまでの区間。
	bool bFailed = false; // 直近の起動結果。
};
