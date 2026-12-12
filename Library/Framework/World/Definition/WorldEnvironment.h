// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// ワールド固有の太陽光と空の明るさ、描画後の色の調整。未指定のワールドは従来の表示を使う。
struct FWorldEnvironment
{
	bool bEnabled = false; // このワールドの環境設定を使う。
	float32 SunYaw = -48.0f; // 太陽の方位角（度）。
	float32 SunElevation = 53.0f; // 地平線からの太陽の高さ（度）。
	float32 SunLux = 100000.0f; // 太陽に正対した面が受ける照度（ルクス）。
	float32 SkyLight = 0.28f; // 空から届く光の強さ（0～1）。
	bool bPostProcess = true; // 描画後の色の調整を使う。
	float32 ExposureEV = 0.0f; // 露出補正（段）。正の値で明るくする。
	float32 Vignette = 0.18f; // 画面の周辺を暗くする強さ（0～1）。
	float32 Desaturation = 0.0f; // 彩度の低下量（1で白黒）。
};
