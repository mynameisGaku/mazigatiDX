// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/World/Definition/WorldPostProcessSettings.h"
#include "Library/Math/Vector3.h"

// カメラが入ったときに指定した画面効果を上書きする領域。位置、回転、拡大には配置物の姿勢を使う。
struct FWorldPostProcessVolume : public FWorldPostProcessSettings
{
	bool bEnabled = true; // この領域の設定を反映する。
	bool bUnbound = false; // 箱の内外を問わずワールド全体に反映する。
	float32 Priority = 0.0f; // 重なった領域では大きい値を優先する。
	float32 BlendRadius = 1.0f; // 箱の外で効果がなくなるまでの距離。ワールド単位。
	FVector3 HalfExtent = FVector3( 2.0f, 2.0f, 2.0f ); // 拡大前の中心から各面までの距離。

	// 無効にした設定も含め、箱の大きさと効果の値がすべて有限かつ範囲内なら真。
	bool IsValid() const;
};
