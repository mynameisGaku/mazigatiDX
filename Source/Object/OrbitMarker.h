// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Object/GameObject.h"
#include "Library/Math/Math.h"

class CTransformComponent;

// 親が回転すると子や孫が周回する、軌道表示用の四角形。
class COrbitMarker : public CGameObject
{
public:
	// 位置と回転速度、表示する四角形の半径と色を受け取る。
	COrbitMarker( const FVector3& InLocalPosition, float32 InSpinDegreesPerSecond, int32 InHalfSizePixels, const FColor32& InColor );

	// 親を基準に初期位置を設定する。
	void OnSpawn() override;
	// 1 フレーム分の回転を現在の向きに加える。
	void Tick( float32 DeltaTime ) override;
	// ワールド座標を画面に投影して四角形を描く。
	void Draw( FDrawContext& CommandList ) override;
	// 検査画面から回転速度を編集できるようにする。
	void InspectProperties( IPropertyInspector& Inspector ) override;

	// 現在の向きを維持したまま、次の更新で使う回転速度を変える。
	void SetSpinDegreesPerSecond( float32 NewSpeed );

private:
	FVector3 InitialLocalPosition; // 生成時の親に対する位置。
	float32 SpinDegreesPerSecond; // 1 秒間の回転角度。
	int32 HalfSizePixels; // 四角形の一辺の半分。
	FColor32 Color; // 画面に表示する色。
	CTransformComponent* Transform = nullptr; // 生成時にこの物体に追加した位置と向きの成分。
};
