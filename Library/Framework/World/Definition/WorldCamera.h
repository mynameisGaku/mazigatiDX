// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/World/Definition/WorldPostProcessSettings.h"
#include "Library/Math/Transform.h"

// ワールドに置く透視カメラ。位置と向きは親を含むオブジェクトの姿勢を使う。
struct FWorldCamera
{
	float32 FovY = NMath::ToRadians( 60.0f ); // 縦の視野角。画面とファイルでは度、内部ではラジアン。
	float32 Near = 0.1f; // 手前の描画限界。
	float32 Far = 1000.0f; // 奥の描画限界。
	bool bAutoActivate = false; // 再生開始時にプレイヤー 0 の視点にする。
	FWorldPostProcessSettings PostProcess; // このカメラから見たときだけ適用する画面効果。

	// 保存と描画の両方で扱える視野角と距離、画面効果であれば真。
	bool IsValid() const;
	// 大きさをレンズに反映せず、ローカルの前方と上方向で視点を作る。
	FCamera MakeCamera( const FTransform& World ) const;
};
