// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Object/GameObject.h"
#include "Library/Math/Math.h"
#include "OrbitMarker.generated.h"

class CTransformComponent;

// 親が回転すると子や孫が周回する。ワールド再生では配置に含めた立方体を描く。
GXCLASS( DisplayName="軌道マーカー" )
class COrbitMarker : public CGameObject
{
	GXGENERATED_BODY()

public:
	// 配置前に姿勢を受け取る部品を用意する。
	void OnSpawn() override;
	// 1 フレーム分の回転を現在の向きに加える。
	void Tick( float32 DeltaTime ) override;
	// 通常のゲームではワールド座標を画面に投影して四角形を描く。
	void Draw( FDrawContext& CommandList ) override;
	// 検査画面から回転速度を編集できるようにする。
	void InspectProperties( IPropertyInspector& Inspector ) override;

	// 現在の向きを維持したまま、次の更新で使う回転速度を変える。
	void SetSpinDegreesPerSecond( float32 NewSpeed );
	// 通常起動のときだけ、配置した立方体の色を使って 2D 表示する。
	void EnableSprite( const FColor32& InColor );

private:
	GXPROPERTY( Default=0, Min=-3600, Max=3600, DisplayName="毎秒の回転角" )
	float32 SpinDegreesPerSecond; // Z 軸を中心に 1 秒間に回転する角度。
	GXPROPERTY( Default=5, Min=1, Max=512, DisplayName="2D 表示の半幅" )
	int32 HalfSizePixels; // 四角形の一辺の半分。
	FColor32 Color = FColor32::White; // 通常起動のときの表示色。
	bool bDrawSprite = false; // ワールド再生では 3D と重ねて描かない。
	CTransformComponent* Transform = nullptr; // この物体の親に対する位置と向き。
};
