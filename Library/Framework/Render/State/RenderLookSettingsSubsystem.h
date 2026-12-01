// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Render/IRenderLookSettings.h"
#include "Library/Framework/Subsystem/AppSubsystem.h"

//=============================================================================
// CRenderLookSettingsSubsystem
//   描画の見た目の設定（IRenderLookSettings）を持つ。どのバックエンドでも作られる（値を持つだけ）。DX12 のプラットフォームが、フレームの初めに読んで、描画へ渡す。
//   GetAppSubsystem<IRenderLookSettings>() で取る。
//=============================================================================
class CRenderLookSettingsSubsystem : public CAppSubsystem, public IRenderLookSettings
{
public:
	bool SetSceneExposure( const FSceneExposure& Exposure ) override;
	FSceneExposure GetSceneExposure() const override;
	bool SetSceneBloom( const FSceneBloom& Bloom ) override;
	FSceneBloom GetSceneBloom() const override;

private:
	FSceneExposure SceneExposure; // 既定は FSceneExposure::DefaultEv
	FSceneBloom SceneBloom;       // 既定は、弱くオン
};
