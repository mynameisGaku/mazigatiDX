// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Tickable/ITickable.h"
#include "Library/Framework/Component/Component.h"
#include "MovePlane.h"
#include "Mover.generated.h"

// 矢印キーで配置したアクターを指定した平面上で動かす部品。
GXCLASS( DisplayName="移動" )
class CMover : public CComponent, public ITickable
{
	GXGENERATED_BODY()

public:
	// 経過秒数に合わせて移動する。位置を持たない場合は何もしない。
	void Tick( float32 DeltaTime ) override;

private:
	GXPROPERTY( Max=100.0, Min=0.0, Default=4.0, DisplayName="移動速度", Category="移動", Step=0.1, ToolTip="毎秒の移動距離" )
	float32 Speed; // 斜めでも 1 秒に進む距離を一定にする。

	GXPROPERTY( Default=3, Min=1, Max=10, Category="移動", DisplayName="ダッシュ倍率" )
	int32 SprintMultiplier; // Shift を押している間の速度の倍率。

	GXPROPERTY( Category="移動", DisplayName="移動平面", Default=EMovePlane::XZ )
	EMovePlane Plane; // 方向キーが動かす平面。
};
