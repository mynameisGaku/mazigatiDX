// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Tickable/ITickable.h"
#include "Library/Framework/Component/Component.h"

// 矢印キーで配置したアクターを水平面上で動かす部品。
class CMover : public CComponent, public ITickable
{
public:
	// 経過秒数に合わせて移動する。位置を持たない場合は何もしない。
	void Tick( float32 DeltaTime ) override;
};
