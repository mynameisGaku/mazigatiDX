// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Input/ViewportInput.h"
#include "Library/Framework/Engine/TimeControl.h"
#include "Library/Framework/Subsystem/GameInstanceSubsystem.h"
#include "Library/Framework/World/Editor/EditorCamera.h"
#include "Library/Framework/World/Runtime/WorldPlaySnapshot.h"
#include "Library/Platform/System/PlayProcess.h"

class CScene;
class ISharedViewport;
class IViewportInput;
class FWorldBindings;

// 起動時に選んだワールドと再生操作を、ゲーム本体とそのシーンの間で共有する。
class CWorldPlaySubsystem final : public CGameInstanceSubsystem
{
public:
	// 再生元またはワールドを指定した起動だけで作る。
	bool ShouldCreateSubsystem( CGameInstance& GameInstance ) const override;
	// 編集中の複製か保存された定義を取得する。読み込めないときは起動元に失敗を伝える。
	void Initialize( FSubsystemCollection& Collection ) override;
	// 共有画像が接続を参照しなくなってから起動元との接続を解放する。
	void Deinitialize() override;
	// ゲームのシーン開始時に定義とタグの対応から物体を作る。二重配置や不正な入力では偽。
	bool SpawnWorld( CScene& Scene, const FWorldBindings& Bindings );
	// 入力を受けてゲームに渡す経過秒を決める。一時停止中と終了時は更新しない。
	bool BeginFrame( float32& DeltaTime );
	// 最初のシーンがワールドを受け取ったかを検査する。
	void EndFrame();
	// 操作対象を離れ、ゲームの時間とは独立に自由カメラを動かしているときに真。
	bool IsObserver() const { return bObserver; }
	// 自由カメラが有効な間に描画へ渡す視点を取得する。
	const FCamera& GetObserverCamera() const { return ObserverCamera; }
	// 読み込みや初期配置、画面の共有に失敗した場合に真。
	bool HasFailed() const { return bFailed; }

private:
	// 起動元の入力をまとめ、一時停止中もゲームか自由カメラの片方に渡す。
	void UpdateViewportInput( float32 DeltaTime );
	// 自由カメラへ切り替えたコマに、配置後のカメラの位置と向きを引き継ぐ。
	void StartObserver();
	// フォーカスのある画面だけで、時間を止めても視点の操作を続ける。
	void MoveObserver( float32 DeltaTime );
	// 起動元に失敗を伝え、別のシーンを誤って動かさずに終了する。
	void Fail( const char* Reason );

	FWorldPlaySnapshot Snapshot; // 配置前の定義と視点。
	TUniquePtr<NPlayProcess::CSession> Connection; // ゲーム単体での再生なら空。
	ISharedViewport* Sender = nullptr; // 接続を借りてゲームの主画面を送る描画側の窓口。
	IViewportInput* InputSink = nullptr; // ゲーム入力を差し替えている間だけ借りる。
	FViewportInput Viewport; // コマの間は押し続けた状態を保持する。
	uint32 GameButtons = 0; // 操作対象を離れたときに解放を一度だけ伝えるための前回値。
	bool bObserver = false; // 一時停止とは独立したカメラの切り替え状態。
	FTransform ObserverFrame; // 離れた瞬間の前方と上向き。ロールや真上を向いた姿勢も保つ。
	FEditorCamera Navigation; // 編集画面と共通の平行移動や回転を計算する。
	FCamera ObserverCamera; // ゲーム側の視点は上書きせずに表示だけ切り替える。
	FEngineTimeControl Clock; // 停止中も入力や C++ の差し替えを受けられるようシーンの時間だけを管理する。
	bool bSpawned = false; // 最初のシーンでワールドの配置が済んだか。
	bool bFailed = false; // 読み込み失敗を通常の停止と区別する。
};
