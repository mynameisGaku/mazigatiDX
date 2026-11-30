// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

//=============================================================================
// FSceneExposure
//   標準見た目の 3D（DX12 の --dx12-look=standard。Docs/R7_COLOR_SPACE.md）の露出。3D の区間を書き戻すとき、3D の光に 2 の Ev 乗を掛けてから、トーンマップする。
//   2D・UI と、3D が触れていない画素には掛けない。互換見た目・DxLib・Null では、値を持つだけ（何も変わらない）。
//
//   IRenderLookSettings* Look = GetAppSubsystem<IRenderLookSettings>();
//   FSceneExposure Exposure;
//   Exposure.Ev = 0.5f;   // 既定より少し明るく
//   Look->SetSceneExposure( Exposure );
//=============================================================================
struct FSceneExposure
{
	// 既定の段: 光を線形の光で計算すると、互換見た目の明るさで決めた光（光の和が 1 を超えていた場面）は暗めになるので、一律に少し上げる
	// （見本 9 個で、互換見た目の明るさへ戻すのに要る段の平均。Docs/R7_COLOR_SPACE.md の段階 C1）
	static constexpr float32 DefaultEv = 0.25f;
	// 段の範囲（これより外は、端の値にする）
	static constexpr float32 MinEv = -16.0f;
	static constexpr float32 MaxEv = 16.0f;

	float32 Ev = DefaultEv; // 露出の段（0 = 1 倍、1 = 2 倍、-1 = 半分）

	// 3D の光に掛ける倍率（2 の Ev 乗。段は MinEv〜MaxEv に収める。有限でない段は 0 段 = 1 倍）
	float32 GetMultiplier() const;
};
