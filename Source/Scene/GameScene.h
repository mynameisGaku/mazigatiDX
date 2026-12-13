// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Framework/LiveCoding/LiveModuleHost.h"
#include "Library/Framework/Scene/Scene.h"
#include "Library/Physics/PhysicsSubsystem.h"
#include "LiveCoding/GameModuleFrame.h"

class COrbitMarker;

// 物理のボールと親子の軌道を表示するシーン。開発時は軌道の C++ を実行中に更新できる。
class CGameScene : public CScene, public IPhysicsScene
{
	friend struct ::FLiveGameClass; // 更新と描画だけを実行中に差し替える。

protected:
	// 床と物体を作り、明示した場合のみゲーム用の DLL を準備する。
	void OnEnter() override;
	// ゲーム用の DLL と物理の表示設定を解放する。
	void OnExit() override;
	// 各物体の更新前に入力と DLL のビルド結果を受け取る。
	void OnTick( float32 DeltaTime ) override;
	// 操作とビルド状況を画面上部に表示する。
	void OnDraw() override;

private:
	// 次の番号に対応するボールを追加する。
	void SpawnBall();
	// ゲーム本体と同じツリーの C++ をビルドする。進行中なら二重に起動しない。
	void CompileLiveModule();
	// このフレームの速度を適用する。無効な出力なら直前の速度を保つ。
	void TickLiveModule( float32 DeltaTime );

	int32 NumSpawned = 0; // ボールの生成数。
	TLiveModuleHost<FGameModuleFrame> LiveModule; // このゲームシーンが実行する C++ とその状態。
	TWeakPtr<COrbitMarker> SunMarker; // 惑星を回す親。物体の寿命はシーンが管理する。
	TWeakPtr<COrbitMarker> PlanetMarker; // 月を回す親。
	FGameModuleFrame LiveFrame; // 表示に使う最後の正常な結果。
	bool bLiveCoding = false; // 起動時に C++ の実行を指定したか。
	bool bInvalidFrame = false; // 直前の出力に使えない数値が含まれていたか。
	bool bWorldPlay = false; // ワールドを指定した場合は見本専用の表示と入力を省く。
};
