// SPDX-License-Identifier: MIT
#ifndef FRAMEWORK_DEBUGUI_EFFECTEDITORCURVEGRAPH_H
#define FRAMEWORK_DEBUGUI_EFFECTEDITORCURVEGRAPH_H

#include "Library/Framework/Effect/Curve/EffectColorCurve.h"
#include "Library/Framework/Effect/Curve/EffectScalarCurve.h"

//-----------------------------------------------------------------------------
// 曲線のグラフ: 点をドラッグで動かし、空いた所のダブルクリックで足し、点の右クリックで消す。
// 不正なキーを含む曲線は表示だけにする。戻り値は曲線が変わったか、bInputEnded は 1 回の操作が終わったか
// （ドラッグの間は false のままなので、呼び出し側は 1 回のドラッグを 1 つの編集にまとめられる）。
//-----------------------------------------------------------------------------
namespace NEffectEditorUI
{
	// 横が寿命、縦が値のグラフ。縦の目盛りは、キーの値が収まる範囲を自動で選ぶ。
	bool DrawScalarCurveGraph( FEffectScalarCurve& Curve, float32 DefaultValue, float32 Minimum, float32 Maximum, bool& bInputEnded );
	// 寿命に沿う色の帯。点は横にだけ動き、足した点はその位置の色から始まる。
	bool DrawColorCurveGraph( FEffectColorCurve& Curve, bool& bInputEnded );
}

#endif
