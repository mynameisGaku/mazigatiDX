// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/String.h"
#include "Library/Framework/LiveCoding/LiveModuleAPI.h"
#include "Source/LiveCoding/Windows/WindowsLiveModule.h"

struct FWorldEditorState;

// エディターのゲームスレッドで、使用中の DLL を保ったまま次の世代を用意する。
class CEditorLiveCoding final
{
public:
	// エディターより先に DLL の終了処理を呼ぶ。
	~CEditorLiveCoding();
	// 明示操作でビルドを予約する。実行中かソースがなければ開始しない。
	bool Compile( const FString& ProjectRoot );
	// 次の更新でのみ、選択物への変更を許可する。
	void RequestRun();
	// 画面描画の外でビルド結果を受け取り、選択とモジュールの状態を更新する。
	void Tick( FWorldEditorState& World, float32 DeltaSeconds );
	// 実行中の世代を解放する。エディター終了時にも呼ぶ。
	void Shutdown();
	// ビルドの重複を防ぐための表示状態。
	bool IsBuilding() const { return bBuilding; }
	// 使えるモジュールがひとつ以上あるかを返す。
	bool IsLoaded() const { return Active != INDEX_NONE; }
	// ビルド結果とツールが返した情報を日本語または英語で返す。
	FString GetStatus() const;
	// コンパイル時の診断を収めたファイル。開始前は空。
	FString GetLogPath() const;

private:
	// 形式を検査し、状態の移行まで成功した場合だけ旧版と差し替える。
	bool Activate( int32 Slot );
	// 現在のモジュールへの呼び出しを終了し、コードを解放する。
	void ReleaseActive();

	CWindowsLiveModule Slots[2]; // 使用中と候補。更新成功後に役割を入れ替える。
	const FLiveModuleAPI* API = nullptr; // 現在の DLL が保持する表。解放前に必ず切り離す。
	double Values[FLiveModuleAPI::Capacity]{}; // DLL を差し替えても残るデータ。
	int32 Active = INDEX_NONE; // 実行可能な世代の添字。
	int32 Generation = 0; // 正常な反映回数。
	bool bBuilding = false; // 子プロセスの終了を待っているか。
	bool bRun = false; // 次回更新でツールを一度実行する。
	bool bFailed = false; // 直近のビルドまたは適用が失敗したか。
	FString Directory; // ビルドごとに新しい出力先を使う。
	FString Caption; // 現在のツールから受け取った短い状態。
};
