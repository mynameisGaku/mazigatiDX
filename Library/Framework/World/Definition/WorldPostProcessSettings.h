// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Render/SceneExposure.h"
#include "Library/Core/Types/TypeDefinition.h"

// カメラと領域で共通の画面効果。上書きを外しても編集した値を保存する。
struct FWorldPostProcessSettings
{
	float32 BlendWeight = 1.0f; // 有効な項目すべてに掛ける強さ（0～1）。
	bool bOverrideExposure = false; // 描画後の露出補正を上書きする。
	bool bOverrideVignette = false; // 周辺減光を上書きする。
	bool bOverrideDesaturation = false; // 彩度の低下量を上書きする。
	bool bOverrideBloomIntensity = false; // 光のにじみの強さを上書きする。
	bool bOverrideBloomThreshold = false; // 光がにじみ始める明るさを上書きする。
	float32 ExposureEV = 0.0f; // 露出補正（-4～4 段）。
	float32 Vignette = 0.18f; // 画面の周辺を暗くする強さ（0～1）。
	float32 Desaturation = 0.0f; // 彩度の低下量（1 で白黒）。
	float32 BloomIntensity = 0.25f; // 光のにじみの強さ（0～8）。
	float32 BloomThreshold = 1.0f; // 光がにじみ始める明るさ（0～64）。

	static constexpr float32 MinAutoKey = 0.001f; // 自動露出の目標輝度の下限。
	static constexpr float32 MaxAutoKey = 4.0f; // 自動露出の目標輝度の上限。
	static constexpr float32 MinAutoSpeed = 0.0f; // 速さ 0 では最初に測った露出を保つ。
	static constexpr float32 MaxAutoSpeed = 20.0f; // 明るさの変化に追従する速さの上限。
	bool bOverrideAutoExposure = false; // 露出を自動で調整するかを上書きする。
	bool bAutoExposure = false; // 3D の明るさを測って露出を調整する。
	bool bHistogramExposure = false; // 自動のとき、明るさの分布から指定範囲だけを測る。
	bool bOverrideAutoMinEv = false; // 自動露出の下限を上書きする。
	bool bOverrideAutoMaxEv = false; // 自動露出の上限を上書きする。
	bool bOverrideAutoKey = false; // 目標の明るさを上書きする。
	bool bOverrideAutoSpeed = false; // 明るさの変化に追従する速さを上書きする。
	float32 AutoMinEv = FSceneExposure{}.AutoMinEv; // 補正を足す前の露出の下限（段）。
	float32 AutoMaxEv = FSceneExposure{}.AutoMaxEv; // 補正を足す前の露出の上限（段）。
	float32 AutoKey = FSceneExposure{}.AutoKey; // 3D の平均の明るさをこの輝度に近づける。
	float32 AutoSpeed = FSceneExposure{}.AutoSpeed; // 目標の露出に近づく速さ（毎秒）。

	bool bOverrideAutoLowPercent = false; // 測光する範囲の暗い側を上書きする。
	bool bOverrideAutoHighPercent = false; // 測光する範囲の明るい側を上書きする。
	float32 AutoLowPercent = FSceneExposure{}.AutoLowPercent; // 暗い画素から数えた測光開始位置（%）。
	float32 AutoHighPercent = FSceneExposure{}.AutoHighPercent; // 暗い画素から数えた測光終了位置（%）。

	bool bOverrideAutoSpeedUp = false; // 暗い所から明るい所へ移るときの速さを上書きする。
	bool bOverrideAutoSpeedDown = false; // 明るい所から暗い所へ移るときの速さを上書きする。
	float32 AutoSpeedUp = 3.0f; // 明るい環境に順応する速さ（段／秒）。
	float32 AutoSpeedDown = 1.0f; // 暗い環境に順応する速さ（段／秒）。
	bool bOverrideMeteringMask = false; // 視点内でどの部分を重視して測るかを上書きする。
	FSceneMeteringMask MeteringMask; // 基本測光とヒストグラム測光に共通の重み。既定は全域が白。

	// 編集や合成で測光範囲が狭くなりすぎたら、指定した側を優先して最小幅を確保する。
	static void ConstrainHistogramRange( float32& LowPercent, float32& HighPercent, bool bKeepLow );

	// 全数値が有限かつ範囲内で、両端を指定した露出と測光の範囲が正しければ真。
	bool IsValid() const;

	// 方式、測光範囲、順応速度、マスクなど自動露出の設定を一つでも上書きする場合は真。
	bool HasAutoExposureOverrides() const;

	// 強さにかかわらず、一つ以上の項目で上書きを指定していれば真。
	bool HasOverrides() const;
};
