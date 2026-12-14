// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Object/GameObject.h"

// 配置された位置を基準に上下を往復するアクター。
class CMovingActor : public CGameObject
{
public:
	// 経過秒数に合わせて移動する。位置を持たない場合は何もしない。
	void Tick( float32 DeltaTime ) override;

private:
	float32 Phase = 0.0f; // この個体の往復運動で現在の位置を示す角度。
};
