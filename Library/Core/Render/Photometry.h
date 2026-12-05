// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/TypeDefinition.h"

//=============================================================================
// NPhotometry
//   光の SI 単位（ルクス・カンデラ・ルーメン・ニト）と、標準見た目の 3D の「線形の光の値」の、換算。純粋な計算で、GPU を使わない。
//   Docs/R7_COLOR_SPACE.md の「段階 C5: 光の SI 単位」。
//
//   線形の光の値（FLight の色・FSubstrateLighting の色など）は、基準の露出（EV100 = ReferenceEv100）で撮ったときの、画面の明るさそのもの。
//   露出（FSceneExposure）は、その基準からのずれ: 露出の段 Ev = ReferenceEv100 - カメラの EV100。
//   物理量との対応（ISO 12232 の露出の式 1 / ( 1.2 x 2^EV100 ) と、拡散面の L = 照度 x 反射率 / π）:
//     照度 E（ルクス）の平行光・光度 I（カンデラ）の点光源（照度は I / 距離²。距離はメートル = ワールドの 1 単位）
//       線形の光の値 = E x 露出の倍率( ReferenceEv100 ) / π
//     輝度 L（ニト）の自分で光る色: 線形の値 = L x 露出の倍率( ReferenceEv100 )
//   例: 基準の露出（EV100 15、晴れた屋外）で、線形の値 1 の太陽は、約 12 万ルクス。
//   換算は、基準の露出で固定。実行中の露出（カメラの EV100）を変えても、光の値は変わらず、画面の明るさだけが変わる。
//=============================================================================
namespace NPhotometry
{
	// 線形の光の値 1 が対応する、基準の露出（カメラの EV100。晴れた屋外の撮影）
	constexpr float32 ReferenceEv100 = 15.0f;

	// ISO 12232 の露出の式の定数（倍率 = 1 / ( 1.2 x 2^EV100 )）
	constexpr float32 ExposureConstant = 1.2f;

	// カメラの EV100 の、露出の倍率（シーンの輝度 [ニト] に掛けて、線形の明るさへ）。有限でない EV100 は 0
	float32 GetExposureScale( float32 Ev100 );

	// 基準の露出（ReferenceEv100）の倍率
	float32 GetReferenceExposureScale();

	// 平行光の照度（ルクス）<-> 線形の光の値
	float32 LuxToLinear( float32 Lux );
	float32 LinearToLux( float32 Linear );

	// 点光源・スポットライトの光度（カンデラ。光源のすぐそば、1 メートルでの照度）<-> 線形の光の値（距離 1 での値。距離の 2 乗で弱まる前）
	float32 CandelaToLinear( float32 Candela );
	float32 LinearToCandela( float32 Linear );

	// 全方向に同じ強さで光る点光源の、光度（カンデラ）= ルーメン / 4π。ルーメンが負なら、負の光度（光を吸う）
	float32 LumensToCandelaPoint( float32 Lumens );
	float32 CandelaToLumensPoint( float32 Candela );

	// スポットライトの、光度（カンデラ）= ルーメン / 円錐の立体角（円錐の全角 OuterAngle [ラジアン] の立体角 2π( 1 - cos( OuterAngle / 2 ) )）。
	// 全角が 0 以下・π より大きい・有限でないときは 0
	float32 LumensToCandelaSpot( float32 Lumens, float32 OuterAngle );
	float32 CandelaToLumensSpot( float32 Candela, float32 OuterAngle );

	// 自分で光る色の輝度（ニト = cd/m²）<-> 線形の光の値
	float32 NitsToLinear( float32 Nits );
	float32 LinearToNits( float32 Linear );
}
