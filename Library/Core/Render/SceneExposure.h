// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"
#include "Library/Core/Render/Photometry.h"
#include "Library/Core/Render/SceneBloom.h"
#include "Library/Core/Render/SceneMeteringMask.h"

// 露出の決め方
enum class ESceneExposureMode : uint8
{
	Fixed, // Ev の段のまま（既定）
	Auto,  // 3D の全測光点の輝度を対数で平均する。Ev は、その上に足す補正。
	Histogram, // 暗い順に並べたときに指定した割合の範囲にある輝度だけを使う。
};

//=============================================================================
// FSceneExposure
//   標準見た目の 3D（DX12 の --dx12-look=standard。Docs/R7_COLOR_SPACE.md）の露出。3D の区間を書き戻すとき、3D の光に 2 の Ev 乗を掛けてから、トーンマップする。
//   2D・UI と、3D が触れていない画素には掛けない。互換見た目・DxLib・Null では、値を持つだけ（何も変わらない）。
//   自動露出（Mode = Auto）: 3D が触れた画素の輝度の対数の平均（幾何平均）を測り、AutoKey / 平均（AutoMinEv〜AutoMaxEv の段に収める）へ、
//   時間をかけて近づける（AutoSpeed）。測るのも近づけるのも GPU で行う（CPU へ読み戻さない）。描画先ごとに、別に追う。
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
	// カメラの EV100 で表した既定（基準の露出 NPhotometry::ReferenceEv100 との差が、DefaultEv。光の SI 単位との対応は Docs/R7_COLOR_SPACE.md の段階 C5）
	static constexpr float32 DefaultCameraEv100 = NPhotometry::ReferenceEv100 - DefaultEv;
	// 段の範囲（これより外は、端の値にする）
	static constexpr float32 MinEv = -16.0f;
	static constexpr float32 MaxEv = 16.0f;
	static constexpr float32 TransitionEv = 1.5f; // 方向別の順応を一定速度から指数減衰へ切り替える残りの段数。
	static constexpr float32 MinPercentSpan = 0.1f; // 測光する範囲の最小幅（百分率の差）。

	ESceneExposureMode Mode = ESceneExposureMode::Fixed;
	float32 Ev = DefaultEv;     // 露出の段（0 = 1 倍、1 = 2 倍、-1 = 半分）。自動露出では、測って決めた露出に足す補正
	float32 AutoMinEv = -2.0f;  // 自動露出が選ぶ段の範囲（補正を足す前）
	float32 AutoMaxEv = 2.0f;
	float32 AutoKey = 0.18f;    // 自動露出: 3D の明るさ（幾何平均）を、この線形の明るさへ寄せる（中間の灰色）
	float32 AutoSpeed = 2.0f;   // 自動露出: 近づく速さ（1 秒で、残りの差（段）が e の -AutoSpeed 乗になる）

	float32 AutoLowPercent = 10.0f; // ヒストグラムで測光を始める累積割合（暗い側からの百分率）。
	float32 AutoHighPercent = 90.0f; // 測光を終える累積割合（同じく暗い側からの百分率）。

	float32 AutoSpeedUp = -1.0f; // 暗所から明所へ移ったときの段数毎秒。−1 は共通の順応速度を使う。
	float32 AutoSpeedDown = -1.0f; // 明所から暗所へ移ったときの段数毎秒。−1 は共通の順応速度を使う。
	FSceneMeteringMask MeteringMask; // 画面のどこを重く測るか。両方の測光方式で使う。

	// 基本測光かヒストグラム測光を選んでいるかを返す。
	bool IsAutomatic() const;

	// カメラの EV100 で露出を決める（Ev = ReferenceEv100 - EV100。物理の露出の式と同じ）。有限でない値は何もしない。自動露出では、Ev は補正なので、測った露出の上に足される
	void SetCameraEv100( float32 CameraEv100 );
	// 今の Ev を、カメラの EV100 で読む（ReferenceEv100 - Ev）。自動露出では、補正を除いた基準からの差
	float32 GetCameraEv100() const;

	// 3D の光に掛ける倍率（2 の Ev 乗。段は MinEv〜MaxEv に収める。有限でない段は 0 段 = 1 倍）
	float32 GetMultiplier() const;
	// 方式、段数、目標、速さと百分率が有効で、測光区間に必要な幅があるかを返す。
	bool IsValid() const;
};

// 0 段（1 倍）の固定の露出（描画器の既定。アプリの既定の段は、IRenderLookSettings から来る）
FSceneExposure MakeNeutralSceneExposure();
