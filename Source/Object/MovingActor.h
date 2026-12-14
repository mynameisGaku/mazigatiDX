// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/World/Runtime/WorldProperty.h"
#include "Library/Framework/Object/GameObject.h"

// 配置された位置を基準に上下を往復するアクター。
class CMovingActor : public CGameObject
{
public:
	// 経過秒数に合わせて移動する。位置を持たない場合は何もしない。
	void Tick( float32 DeltaTime ) override;

private:
	WORLD_VECTOR3( CMovingActor, Offset, 0.0f, 0.5f, 0.0f ); // 中心から片側の折り返し地点までの変位。
	WORLD_FLOAT( CMovingActor, Period, 2.0f, 0.05f, 120.0f ); // 1 往復にかける秒数。
	float32 Phase = 0.0f; // この個体の往復運動で現在の位置を示す角度。
};
