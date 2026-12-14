// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Tickable/ITickable.h"
#include "Library/Framework/Component/Component.h"
#include "CameraAxisScale.h"
#include "CameraControl.generated.h"

// 配置したカメラの向きと位置をマウスとキーで操作する部品。
GXCLASS( DisplayName="カメラ操作" )
class CCameraControl : public CComponent, public ITickable
{
	GXGENERATED_BODY()

public:
	// 経過秒数に合わせて移動する。位置を持たない場合は何もしない。
	void Tick( float32 DeltaTime ) override;

private:
	GXPROPERTY( Min=0, Max=100, Default=6, Step=0.1, DisplayName="移動速度", Category="移動" )
	float32 Speed; // 親の拡大率によらずワールド上で 1 秒に進む距離。

	GXPROPERTY( Min=0, Max=0.05, Default=0.003, Step=0.0001, DisplayName="感度", Category="視点", ToolTip="マウス 1 画素あたりの回転角（ラジアン）" )
	float32 Sensitivity; // マウス移動量に掛ける角度。

	GXPROPERTY( DisplayName="上下反転", Category="視点" )
	bool InvertY = false; // 縦方向だけマウスの向きと逆に回す。

	GXPROPERTY( DisplayName="軸ごとの倍率", Category="視点" )
	FCameraAxisScale AxisScale; // 縦と横の感度を個別に補正する。
};
