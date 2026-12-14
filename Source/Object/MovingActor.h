// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Object/GameObject.h"
#include "Library/Math/Vector3.h"
#include "MovingActor.generated.h"

// 配置された位置を基準に上下を往復するアクター。
GXCLASS( DisplayName="往復移動" )
class CMovingActor : public CGameObject
{
	GXGENERATED_BODY()

public:
	// 経過秒数に合わせて移動する。位置を持たない場合は何もしない。
	void Tick( float32 DeltaTime ) override;

private:
	GXPROPERTY( Default=(0.0, 0.5, 0.0), Category="往復移動", DisplayName="変位" )
	FVector3 Offset; // 中心から折り返し地点までの変位。

	GXPROPERTY( Min=0.05, Max=120, Default=2, DisplayName="周期", Category="往復移動", Step=0.05 )
	float32 Period; // 1 往復にかける秒数。
	float32 Phase = 0.0f; // この個体の往復運動で現在の位置を示す角度。
};
