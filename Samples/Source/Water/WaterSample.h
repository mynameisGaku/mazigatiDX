// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Source/Catalog/SampleScene.h"
#include "Source/Water/WaterDemoState.h"

//=============================================================================
// CWaterSample
//   水のマテリアル（EngineContent/Materials/Surface/Water.gxmaterial）の見本。平面の湖と、宙に浮かぶ水の玉に、同じマテリアルを使う。
//     - 水の色と透明度は、後ろの不透明な物までの長さ（水の深さ）で決まる（OpaqueThickness ノード）。浅い岸は、明るく透けて、泡が立つ。
//       深さは、不透明な形を、もう一度、カメラから見た深度の画像（CMaterialSceneDepth）へ描いて測る。形に依らないので、平面でなくてよい。
//     - 波は、ワールドの座標の 3 次元ノイズ（Noise3DNormal）から作る。遠くの細かすぎる波は、画素の大きさに応じて消えるので、ちらつかない。
//     - 反射は、フレネル（F0 = 0.02）で、斜めに見るほど強い。空は、環境マップ。
//   1 キーで深度を切り替え、2 キーで水の玉、3 キーで時間を止める。マウスで回る・ホイールで近づく。
//=============================================================================
class CWaterSample : public CSampleScene
{
protected:
	void OnEnter() override;
	void OnSampleDraw( FImmediateDraw& Screen ) override;

private:
	TSharedPtr<FWaterDemoState> State;
};
