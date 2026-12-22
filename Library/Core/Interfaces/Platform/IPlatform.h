#pragma once
#include "Library/Core/Collection/String.h"
#include "Library/Core/Types/TypeDefinition.h"
#include "Library/Core/Interfaces/Platform/FrameCapture.h"
#include "Library/Platform/System/WindowSettings.h"

//=============================================================================
// IPlatform
//   ウィンドウ・フレーム進行・時間を提供するプラットフォーム層。
//   エンジンとゲームはこのインターフェースだけを知り、DxLib などの実装には依存しない。
//
//   IPlatform* Platform = GetAppSubsystem<IPlatform>();
//   Platform->ToggleFullscreen();
//=============================================================================
class IPlatform
{
public:
	virtual ~IPlatform() = default;

	//-------------------------------------------------------------------------
	// フレーム（CEngine が呼ぶ）
	//-------------------------------------------------------------------------
	virtual bool IsInitialized() const = 0;
	// フレーム開始。終了すべきなら false
	virtual bool BeginFrame() = 0;
	virtual void EndFrame() = 0;

	virtual void RequestExit() = 0;
	virtual bool IsExitRequested() const = 0;

	//-------------------------------------------------------------------------
	// 利用者の操作による終了（実装しなくてもよい）
	//   ウィンドウを閉じる・終了の命令は RequestClose を呼ぶ。撮影後の自動終了などは RequestExit のまま。
	//-------------------------------------------------------------------------
	// 利用者が終了を頼んだ。確認が有効なら終了せずに依頼を覚え、無効ならそのまま終了する
	virtual void RequestClose() { RequestExit(); }
	// 有効にすると、RequestClose の依頼を TakeCloseRequest で受け取れる。確認の画面を出せる側だけが有効にする。未対応の実装では何もしない
	virtual void SetCloseConfirmationEnabled( bool bEnabled ) { (void)bEnabled; }
	// 覚えている終了の依頼を 1 回だけ受け取る
	virtual bool TakeCloseRequest() { return false; }

	//-------------------------------------------------------------------------
	// 時間
	//-------------------------------------------------------------------------
	virtual float32 GetDeltaTime() const = 0;   // 前フレームからの経過秒
	virtual float64 GetTime() const = 0;        // 起動からの経過秒
	virtual uint64  GetFrameCount() const = 0;
	virtual float32 GetFPS() const = 0;

	//-------------------------------------------------------------------------
	// ウィンドウ
	//-------------------------------------------------------------------------
	virtual int32 GetScreenWidth() const = 0;
	virtual int32 GetScreenHeight() const = 0;

	virtual EWindowMode GetWindowMode() const = 0;
	virtual void SetWindowMode( EWindowMode Mode ) = 0;
	// Windowed <-> 直前のフルスクリーン系モード
	virtual void ToggleFullscreen() = 0;

	virtual const FString& GetWindowTitle() const = 0;
	virtual void SetWindowTitle( const FString& Title ) = 0;

	//-------------------------------------------------------------------------
	// マウスカーソル（表示するかどうかはゲーム側が決める。フレームワークは勝手に変えない）
	//-------------------------------------------------------------------------
	virtual bool IsMouseCursorVisible() const = 0;
	virtual void SetMouseCursorVisible( bool bVisible ) = 0;

	//-------------------------------------------------------------------------
	// スクリーンショット（実装しなくてもよい）
	//-------------------------------------------------------------------------
	// 今のフレームの終わり（DelayFrames が 1 以上なら、そのフレーム数あとのフレームの終わり）に、画面（ImGui を含む）を PNG で保存するよう頼む。
	// Path のフォルダは作ってある前提。頼めなければ false
	virtual bool RequestScreenshot( const FString& Path, int32 DelayFrames = 0 ) { (void)Path; (void)DelayFrames; return false; }
	// 画面の画素の受け取り手を登録する（nullptr で外す。1 つだけ）。画面に出す直前に、欲しいフレームの画素を渡す。対応しない実装では何も起きない
	virtual void SetFrameCaptureSink( IFrameCaptureSink* Sink ) { (void)Sink; }
};
