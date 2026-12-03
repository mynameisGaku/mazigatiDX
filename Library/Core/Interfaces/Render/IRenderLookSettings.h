// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Render/SceneExposure.h"

//=============================================================================
// IRenderLookSettings
//   描画の見た目の設定。どのバックエンドでも値を置けるが、効くのは DX12 の標準見た目（--dx12-look=standard。Docs/R7_COLOR_SPACE.md）だけ。
//   置いた値は、次のフレームの初めから効く。ゲームスレッドから使う。
//
//   IRenderLookSettings* Look = GetAppSubsystem<IRenderLookSettings>();
//   FSceneExposure Exposure = Look->GetSceneExposure();
//   Exposure.Ev += 0.5f;
//   Look->SetSceneExposure( Exposure );
//=============================================================================
class IRenderLookSettings
{
public:
	virtual ~IRenderLookSettings() = default;

	// 3D の露出。値が正しくなければ（FSceneExposure::IsValid）、何もせず false。範囲の外の段（Ev）は、端の値にして置く
	virtual bool SetSceneExposure( const FSceneExposure& Exposure ) = 0;
	virtual FSceneExposure GetSceneExposure() const = 0;
	// 3D の bloom（明るい光のにじみ）。値が正しくなければ（FSceneBloom::IsValid）、何もせず false
	virtual bool SetSceneBloom( const FSceneBloom& Bloom ) = 0;
	virtual FSceneBloom GetSceneBloom() const = 0;
	// 次フレームから使う 3D の FXAA を設定する。ゲームスレッドで設定を受理できたら true。
	virtual bool SetSceneFxaaEnabled( bool ) { return false; }
	// ゲームスレッドで、保存した 3D の FXAA 設定を読む。既定は false。
	virtual bool IsSceneFxaaEnabled() const { return false; }
};
