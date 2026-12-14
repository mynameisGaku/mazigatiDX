// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/World/Runtime/WorldProperty.h"
#include "Library/Core/Interfaces/Tickable/ITickable.h"
#include "Library/Framework/Component/Component.h"

// 配置したカメラの向きと位置をマウスとキーで操作する部品。
class CCameraControl : public CComponent, public ITickable
{
public:
	// 経過秒数に合わせて移動する。位置を持たない場合は何もしない。
	void Tick( float32 DeltaTime ) override;

private:
	WORLD_FLOAT( CCameraControl, Speed, 6.0f, 0.0f, 100.0f ); // 親の拡大率によらずワールド上で 1 秒に進む距離。
	WORLD_FLOAT( CCameraControl, Sensitivity, 0.003f, 0.0f, 0.05f ); // マウス 1 画素に対応する回転角（ラジアン）。
	WORLD_BOOL( CCameraControl, InvertY, false ); // 縦方向だけマウスの向きと逆に回す。
};
