// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

//=============================================================================
// FSceneBloom
//   標準見た目の 3D（DX12 の --dx12-look=standard。Docs/R7_COLOR_SPACE.md）の bloom（明るい光のにじみ）。3D の区間を書き戻すとき、
//   露出を掛けたあとの光のうち Threshold を超える分を、半分の大きさへ取り出して、縮めながらぼかし（5 段）、足し戻して広げ、Intensity を掛けて、光へ足す。
//   にじむのは、3D が触れた画素の光だけ（2D・UI はにじまない）。光が Threshold を超えなければ、何も変わらない（2D だけの画素は、1 画素も変わらない）。
//   互換見た目・DxLib・Null では、値を持つだけ（何も変わらない）。
//
//   IRenderLookSettings* Look = GetAppSubsystem<IRenderLookSettings>();
//   FSceneBloom Bloom;
//   Bloom.Intensity = 0.5f;   // 既定より強く
//   Look->SetSceneBloom( Bloom );
//=============================================================================
struct FSceneBloom
{
	// 既定: 弱く、うっすらにじむ強さ（Threshold を超えた光のエネルギーの、この割合を、まわりへ足す）
	static constexpr float32 DefaultIntensity = 0.25f;
	// 既定のしきい値: 露出を掛けたあとの線形の光が 1 を超える分
	static constexpr float32 DefaultThreshold = 1.0f;

	bool bEnabled = true;                 // false なら、にじませない
	float32 Intensity = DefaultIntensity; // 足す強さ（0 以上）
	float32 Threshold = DefaultThreshold; // しきい値（0 以上。線形の光）

	// 値が有限で、Intensity >= 0、Threshold >= 0 か
	bool IsValid() const;
};

// にじませない設定（描画器の既定。アプリの既定は、IRenderLookSettings から来る）
FSceneBloom MakeNeutralSceneBloom();
