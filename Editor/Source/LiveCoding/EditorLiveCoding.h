// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/LiveCoding/LiveModuleHost.h"

struct FWorldEditorState;

// エディターのゲームスレッドで、使用中の DLL を保ったまま次の世代を用意する。
class CEditorLiveCoding final
{
public:
	// 明示操作でビルドを予約する。実行中かソースがなければ開始しない。
	bool Compile( const FString& ProjectRoot );
	// 次の更新でのみ、選択物への変更を許可する。
	void RequestRun();
	// 画面描画の外でビルド結果を受け取り、選択とモジュールの状態を更新する。
	void Tick( FWorldEditorState& World, float32 DeltaSeconds );
	// 実行中の世代を解放する。エディター終了時にも呼ぶ。
	void Shutdown();
	// ビルドの重複を防ぐための表示状態。
	bool IsBuilding() const { return Host.IsBuilding(); }
	// 使えるモジュールがひとつ以上あるかを返す。
	bool IsLoaded() const { return Host.IsLoaded(); }
	// ビルド結果とツールが返した情報を日本語または英語で返す。
	FString GetStatus() const;
	// コンパイル時の診断を収めたファイル。開始前は空。
	FString GetLogPath() const { return Host.GetLogPath(); }

private:
	TLiveModuleHost<FLiveModuleFrame> Host; // 世代と数値状態の管理はゲームと共通。
	bool bRun = false; // 次回更新でツールを一度実行する。
	FString Caption; // 現在のツールから受け取った短い状態。
};
