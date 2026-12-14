// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Scene/Scene.h"
#include "Library/Physics/PhysicsSubsystem.h"

struct FWorldDefinition;

// 物理のボールと親子の軌道を表示するシーン。開発時は軌道の C++ を実行中に更新できる。
class CGameScene : public CScene, public IPhysicsScene
{
	friend struct ::FLiveGameClass; // 更新と描画だけを実行中に差し替える。

public:
	// 通常起動とエディター用の出力に使う初期配置を作る。定義が不正な場合は Out を変えず理由を返す。
	static bool BuildWorld( FWorldDefinition& Out, FString& OutError );

protected:
	// ワールドの配置を復元するか、床と物体を作る。
	void OnEnter() override;
	// 物理の表示設定を元に戻す。
	void OnExit() override;
	// 各物体の更新前に入力を受け取る。
	void OnTick( float32 DeltaTime ) override;
	// 操作とビルド状況を画面上部に表示する。
	void OnDraw() override;

private:
	// 次の番号に対応するボールを追加する。
	void SpawnBall();

	int32 NumSpawned = 0; // ボールの生成数。
	bool bWorldPlay = false; // ワールドを指定した場合は見本専用の表示と入力を省く。
};
