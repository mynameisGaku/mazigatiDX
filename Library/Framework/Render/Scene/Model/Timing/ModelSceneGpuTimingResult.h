// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Render/Scene/Model/SceneRenderPath.h"

// 同じ記録に含まれる全区間が GPU で完了したときだけ公開する値。使わない区間の時間は -1。
struct FModelSceneGpuTimingResult
{
	uint64 SampleId = 0; // 元の描画の記録番号。0 はまだ計測結果がない。
	ESceneRenderPath Path = ESceneRenderPath::Forward; // この記録で使用した描画方式。SampleId が 0 の間は参照しない。
	int32 NumLights = 0; // 既定の方向光を含む有効な全ライト数。
	int32 NumLocalLights = 0; // 上記のうち、点光源とスポットライトの数。
	float64 LightListMs = -1.0; // 区画別のライト一覧の生成時間（ミリ秒）。
	float64 OpaqueMs = -1.0; // 不透明な個体の描画時間（ミリ秒）。
	float64 DeferredLightingMs = -1.0; // Deferred の全画面照明時間（ミリ秒）。
	float64 TranslucencyMs = -1.0; // 半透明な個体の照明・合成時間（ミリ秒）。
};
