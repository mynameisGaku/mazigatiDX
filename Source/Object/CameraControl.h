// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Tickable/ITickable.h"
#include "Library/Framework/Component/Component.h"

// 配置したカメラの向きと位置をマウスとキーで操作する部品。
class CCameraControl : public CComponent, public ITickable
{
public:
	// 経過秒数に合わせて移動する。位置を持たない場合は何もしない。
	void Tick( float32 DeltaTime ) override;
};
