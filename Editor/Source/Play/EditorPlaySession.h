// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/String.h"
#include "Library/Platform/System/PlayProcess.h"
#include "Library/DebugUI/World/IWorldPlayViewport.h"

struct FWorldEditorState;

// 編集中のワールドの複製をゲームで動かし、表示先と操作先を管理する。
class CEditorPlaySession final : public IWorldPlayViewport
{
public:
	// 新しい起動で使う表示先と初期の操作対象。
	enum class EMode : uint8
	{
		Viewport, // 中央にゲームを表示する。
		NewWindow, // 独立したウィンドウを開く。
		Simulate // 中央に表示して自由カメラから始める。
	};

	// 利用中の描画実装で主画面を共有できる場合と画面なしの検査時に真。
	bool CanEmbed() const;
	// 次回の表示先を返す。未対応の描画実装では別ウィンドウを使う。
	EMode GetMode() const { return CanEmbed() ? Mode : EMode::NewWindow; }
	// 実行中の表示先を変えずに次回の起動方法を指定する。
	void SetMode( EMode InMode ) { Mode = InMode; }
	// 実際に中央を使用中かを返す。起動中から終了まで取得できる。
	bool IsViewport() const { return Connection && Connection->IsViewport(); }
	// ゲームから自由カメラに移ったことを確認したら真。
	bool IsObserver() const { return IsViewport() && Connection->IsObserver(); }
	// ゲームか自由カメラへ入力を渡している場合に真。
	bool HasInput() const { return bInput && IsViewport(); }
	// ゲームを止めずに視点と入力先を切り替える。
	void ToggleObserver();
	// キーやマウスの押下を解放し、次のクリックまで入力を渡さない。
	void ReleaseInput();
	// 操作先を付けて、ゲームの一回分の入力を送る。
	void SendInput( const FViewportInput& Input );
	// 余白を除いたゲーム画面と同じ倍率でマウス座標を変換する。
	void DrawPlayViewport() override;
	// 非表示のタブや閉じたパネルに入力が残らないようにする。
	void EndWorkspace( bool bOpen );

	// 同じ構成で再生できるゲームの型情報のパスを返す。対象がないか複数ある場合は空。
	static FString FindGameManifest( const FString& ProjectRoot );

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
	// 再生中または一時停止中のゲームに、現在の配置を別のワールドへ保存するよう要求する。
	void Capture();
	// 保存結果が届くまで連続した要求を防ぐ。
	bool IsCapturing() const { return bCapturing; }
	// 最後に成功した配置保存の相対パス。再度の要求時と失敗時は空。
	const FString& GetLastCapturePath() const { return LastCapturePath; }
	// ゲームが伝えた失敗理由。正常時は空。
	const FString& GetCaptureError() const { return CaptureError; }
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
	EMode Mode = EMode::Viewport; // 直近で使用した再生先。
	bool bObserver = false; // ゲームに送る操作対象。応答を待つ間も新しい入力を正しい側に送る。
	bool bInput = false; // ビューポートをクリックしてから解放するまで真。
	bool bDrawn = false; // このフレームで中央が表示されたかを記録する。
	bool bRetryInput = false; // 送信待ちの解放操作を次の更新で再試行する。
	FMouseState PreviousMouse; // 初回や再取得時の座標の跳びを防ぐ。
	FString Root; // 選択されたゲームの作業フォルダー。
	TUniquePtr<NPlayProcess::CSession> Connection; // エディター終了時にも自分が開いたゲームだけに停止を通知する。
	bool bWithoutWindow = false; // 画面なし起動を子へ引き継ぐ。
	bool bStopping = false; // 停止を送ってから実際に終了するまでの区間。
	bool bFailed = false; // 直近の起動結果。
	bool bCapturing = false; // ゲームから一件の結果を待つ間だけ有効。
	bool bLastCollisionView = false; // ゲームに送った表示状態。変更があったときだけ一度送る。
	bool bEditorShowAll = false; // 再生終了後に戻す編集画面の全体表示。
	bool bEditorShowSelected = true; // 全体表示前の選択限定モードも維持する。
	FString LastCapturePath; // 編集中の文書を切り替えずに保存先をブラウザーで示す。
	FString CaptureError; // 失敗した場合も再生や一時停止は続ける。
};
