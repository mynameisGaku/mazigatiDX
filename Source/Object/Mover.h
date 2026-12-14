// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/World/Runtime/WorldProperty.h"
#include "Library/Core/Interfaces/Tickable/ITickable.h"
#include "Library/Framework/Component/Component.h"

// 矢印キーで配置したアクターを水平面上で動かす部品。
class CMover : public CComponent, public ITickable
{
public:
	// 経過秒数に合わせて移動する。位置を持たない場合は何もしない。
	void Tick( float32 DeltaTime ) override;

private:
	WORLD_FLOAT( CMover, Speed, 4.0f, 0.0f, 100.0f ); // 斜めでも 1 秒に進む距離を一定にする。
	WORLD_INT( CMover, SprintMultiplier, 3, 1, 10 ); // Shift を押している間の速度の倍率。
};
