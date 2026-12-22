// SPDX-License-Identifier: MIT
#pragma once

#include "EditorExitConfirmation.h"
#include "EditorWorkspace.h"
#include "Library/DebugUI/Asset/AssetTools.h"
#include "Library/DebugUI/DebugOverlay.h"
#include "Library/Framework/GameInstance/GameInstance.h"
#include "Source/LiveCoding/EditorLiveCoding.h"
#include "Source/Play/EditorPlaySession.h"

// プロジェクトを開き、各編集画面とエディター専用コマンドの寿命を管理する。
class CEditorApplication : public CGameInstance
{
protected:
	void OnInit() override;
	void OnTick( float32 DeltaTime ) override;
	void OnDraw() override;
	void OnTerm() override;

private:
	// ユーザーの要求でのみ、開いているプロジェクトの C++ をビルドする。
	void CompileLiveModule();
	// 開いているゲームのビルド記録が変わったら、配置に使える型を読み直す。未ビルドなら候補を空にする。
	void RefreshWorldClasses();
	// プロジェクト設定と各編集ツールの入口を表示する。
	void DrawMenuBar();
	// 編集対象の Assets と同じプロジェクトに、次回起動時の描画 API と描画品質を保存する。
	void DrawGraphicsMenu();

	// 開発用と配布用のエディターで同じコマンド入力を開閉する。
	void ToggleConsole();

	TArray<FConsoleRegistration> CultureCommands; // 画面を閉じるときに言語コマンドも解除する。
#if !COG_DEBUG_CONSOLE
	FConsoleWindowState EditorConsole; // ゲーム用のデバッグ機能が無効でもエディターでは入力を受け付ける。
	bool bShowConsole = false; // 配布用のエディターだけが管理する表示状態。
#endif
	FString WorldClassPath; // 前回読み込んだゲームのビルド記録。プロジェクトの変更も区別する。
	FString WorldClassStamp; // 読み込み済みの更新日時。変化がなければ JSON の解析を省く。
	float32 WorldClassDelay = 0.0f; // 次にビルドの更新を確認するまでの秒数。
	FString GraphicsConfigPath; // メニューを開いたときに読み込んだ対象ファイル。
	FString ProjectGraphicsAPI; // 次回起動時の設定。読めない場合は空。
	FString ProjectRenderLook; // 次回 DX12 起動時の見た目。読めない場合は空。
	bool bSaveFailed = false; // ファイル更新に失敗した場合は現在値を維持して知らせる。

	bool bShowOutputLog = false; // コンソールとは別に出力ログを開く。
	bool bIDEShortcutDown = false; // IDE で押し続けても再ビルドを繰り返さない。
	bool bResetLayout = false; // メニューから復元を依頼したフレームでだけ配置を作り直す。
	CDebugOverlay Overlay;
	FAssetToolsState Tools;
	CEditorExitConfirmation ExitConfirmation; // 未保存のまま閉じないようにする。
	FContentDrawerState ContentDrawer; // 画面ごとに開閉し、再生の入力とは分ける。
	CEditorPlaySession Play; // 編集中のデータとゲームの実行を別々に管理する。
	CEditorLiveCoding LiveCoding; // ワールドを閉じる前に実行中のモジュールを解放する。
};
