// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Interfaces/Platform/ILiveGameSession.h"
#include "Library/Framework/LiveCoding/LiveModuleHost.h"

struct FWorldEditorState;

// エディターのゲームスレッドで、使用中の DLL を保ったまま次の世代を用意する。
class CEditorLiveCoding final
{
public:
	// ゲームごとの表示設定だけを復元する。起動だけではビルドや DLL の読み込みを行わない。
	void Initialize( const FString& ProjectRoot );
	// ボタンとショートカットが同じ条件でコンパイルを開始できるかを返す。
	bool CanCompile() const { return bEnabled && !IsBuilding(); }
	// 手動起動を選んだときは、開始するまで IDE のキー操作では実行しない。
	bool IsSessionActive() const { return bSessionActive; }
	// 下部の操作欄にコンパイルとオプションを表示する。
	void DrawCompileButton();
	// 専用のログと設定、画面右下の通知を表示し、ビルド要求を一度だけ返す。
	bool DrawWindows();
	// 明示操作でビルドを予約する。実行中かソースがなければ開始しない。
	bool Compile( const FString& ProjectRoot, const FString& PlayKey = FString() );
	// 次の更新でのみ、選択物への変更を許可する。
	void RequestRun();
	// 画面描画の外でビルド結果を受け取り、選択とモジュールの状態を更新する。
	void Tick( FWorldEditorState& World, float32 DeltaSeconds );
	// 実行中の世代を解放する。エディター終了時にも呼ぶ。
	void Shutdown();
	// ビルドの重複を防ぐための表示状態。
	bool IsBuilding() const { return Host.IsBuilding() || !!GameRequest; }
	// 使えるモジュールがひとつ以上あるかを返す。
	bool IsLoaded() const { return Host.IsLoaded(); }
	// ビルド結果とツールが返した情報を日本語または英語で返す。
	FString GetStatus() const;
	// コンパイル時の診断を収めたファイル。開始前は空。
	FString GetLogPath() const { return bGameBuild ? GameLog : Host.GetLogPath(); }

private:
	// 今回の操作先だけの結果を返し、別のモジュールの成否を混ぜない。
	bool HasFailed() const { return bGameBuild ? GameResult < 0 : Host.HasFailed(); }
	// 起動時のセッションとコンソールの状態。設定変更は次回起動時に反映する。
	enum class EStartup : int32
	{
		Automatic, // コンソールを表示する。
		AutomaticButHidden, // 最初のコンパイルまで表示しない。
		Manual // セッション開始またはコンパイルの操作を待つ。
	};

	// 使用者が設定を変更したときだけ保存する。失敗時もこのセッションでは変更を保つ。
	void SavePreferences();
	// 無効化時は選択への実行予約と現在のモジュールも解放する。
	void SetEnabled( bool bValue );
	// エディター環境設定の Live Coding 項目を描画する。
	void DrawPreferences();
	// 今回のビルドに限ってログ末尾を読み、更新の有無を返す。
	bool RefreshLog();
	// 出力ログとは別に、コンパイル中の診断と結果を表示する。
	void DrawConsole();
	// 操作を遮らず、ビルドの進行と直近の結果を短時間表示する。
	void DrawNotification() const;

	TLiveModuleHost<FLiveModuleFrame> Host; // 世代と数値状態の管理はゲームと共通。
	TUniquePtr<ILiveGameSession> GameRequest; // 同じゲームが起動中なら、ゲーム自身がビルドと反映を行う。
	FString GameLog; // 開いたプロジェクトのゲーム側の診断先。
	int32 GameResult = 0; // 成功した世代番号。待機中は 0、失敗時は負。
	float32 GameWait = 0.0f; // ゲームが異常終了しても操作できるよう、応答を待った時間を測る。
	bool bGameBuild = false; // 直近の操作がゲームを対象にしたか。
	bool bRun = false; // 次回更新でツールを一度実行する。
	FString Caption; // 現在のツールから受け取った短い状態。
	FString SettingsDirectory; // 開いているゲームの Saved/Editor。
	EStartup Startup = EStartup::AutomaticButHidden; // 次回起動時の表示方法。
	bool bEnabled = true; // コンパイル操作とセッションの許可。
	bool bSessionActive = false; // コンソールを利用できる状態。
	bool bShowConsole = false; // 専用コンソールの表示。
	bool bShowPreferences = false; // 設定画面の表示。
	bool bSaveFailed = false; // 前回の設定保存失敗を通知する。
	bool bCompileRequested = false; // ボタンからアプリケーションへ渡す要求。
	float32 NoticeSeconds = 0.0f; // 完了した通知を表示する残り秒数。
	float32 LogDelay = 0.0f; // ログを毎フレーム読み直さないための待ち時間。
	int64 LogSize = -1; // 読み取ったビルドログの大きさ。
	FString LogText; // 現在の世代の出力末尾だけを保持する。
};
