// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Engine/TimeControl.h"
#include "Library/Framework/Subsystem/GameInstanceSubsystem.h"
#include "Library/Framework/World/Runtime/WorldPlaySnapshot.h"
#include "Library/Platform/System/PlayProcess.h"

class CScene;
class FWorldBindings;

// 起動時に選んだワールドと再生操作を、ゲーム本体とそのシーンの間で共有する。
class CWorldPlaySubsystem final : public CGameInstanceSubsystem
{
public:
	// 再生元またはワールドを指定した起動だけで作る。
	bool ShouldCreateSubsystem( CGameInstance& GameInstance ) const override;
	// 編集中の複製か保存された定義を取得する。読み込めないときは起動元に失敗を伝える。
	void Initialize( FSubsystemCollection& Collection ) override;
	// ゲームのシーン開始時に定義とタグの対応から物体を作る。二重配置や不正な入力では偽。
	bool SpawnWorld( CScene& Scene, const FWorldBindings& Bindings );
	// 入力を受けてゲームに渡す経過秒を決める。一時停止中と終了時は更新しない。
	bool BeginFrame( float32& DeltaTime );
	// 最初のシーンがワールドを受け取ったかを検査する。
	void EndFrame();
	// 読み込みや初期配置に失敗した場合に真。
	bool HasFailed() const { return bFailed; }

private:
	// 起動元に失敗を伝え、別のシーンを誤って動かさずに終了する。
	void Fail( const char* Reason );

	FWorldPlaySnapshot Snapshot; // 配置前の定義と視点。
	TUniquePtr<NPlayProcess::CSession> Connection; // ゲーム単体での再生なら空。
	FEngineTimeControl Clock; // 停止中も入力や C++ の差し替えを受けられるようシーンの時間だけを管理する。
	bool bSpawned = false; // 最初のシーンでワールドの配置が済んだか。
	bool bFailed = false; // 読み込み失敗を通常の停止と区別する。
};
