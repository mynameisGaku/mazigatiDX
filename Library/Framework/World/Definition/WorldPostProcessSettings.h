// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// カメラと領域で共通の画面効果。上書きを外しても編集した値を保存する。
struct FWorldPostProcessSettings
{
	float32 BlendWeight = 1.0f; // 有効な項目すべてに掛ける強さ（0～1）。
	bool bOverrideExposure = false; // 露出を上書きする。
	bool bOverrideVignette = false; // 周辺減光を上書きする。
	bool bOverrideDesaturation = false; // 彩度の低下量を上書きする。
	bool bOverrideBloomIntensity = false; // 光のにじみの強さを上書きする。
	bool bOverrideBloomThreshold = false; // 光がにじみ始める明るさを上書きする。
	float32 ExposureEV = 0.0f; // 露出補正（-4～4 段）。
	float32 Vignette = 0.18f; // 画面の周辺を暗くする強さ（0～1）。
	float32 Desaturation = 0.0f; // 彩度の低下量（1 で白黒）。
	float32 BloomIntensity = 0.25f; // 光のにじみの強さ（0～8）。
	float32 BloomThreshold = 1.0f; // 光がにじみ始める明るさ（0～64）。

	// 上書きを外した項目を含め、すべての数値が有限かつ範囲内なら真。
	bool IsValid() const;

	// 強さにかかわらず、一つ以上の項目で上書きを指定していれば真。
	bool HasOverrides() const;
};
