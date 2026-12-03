// SPDX-License-Identifier: MIT
#include "RenderLookSettingsSubsystem.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Math/MathUtils.h"

REGISTER_SUBSYSTEM( CRenderLookSettingsSubsystem )

bool CRenderLookSettingsSubsystem::SetSceneExposure( const FSceneExposure& Exposure )
{
	GAME_THREAD_ONLY( false );
	if ( !Exposure.IsValid() )
	{
		return false;
	}
	SceneExposure = Exposure;
	SceneExposure.Ev = NMath::Clamp( Exposure.Ev, FSceneExposure::MinEv, FSceneExposure::MaxEv );
	return true;
}

FSceneExposure CRenderLookSettingsSubsystem::GetSceneExposure() const
{
	return SceneExposure;
}

bool CRenderLookSettingsSubsystem::SetSceneBloom( const FSceneBloom& Bloom )
{
	GAME_THREAD_ONLY( false );
	if ( !Bloom.IsValid() )
	{
		return false;
	}
	SceneBloom = Bloom;
	return true;
}

FSceneBloom CRenderLookSettingsSubsystem::GetSceneBloom() const
{
	return SceneBloom;
}

bool CRenderLookSettingsSubsystem::SetSceneFxaaEnabled( bool bEnabled )
{
	GAME_THREAD_ONLY( false );
	bSceneFxaaEnabled = bEnabled;
	return true;
}

bool CRenderLookSettingsSubsystem::IsSceneFxaaEnabled() const
{
	GAME_THREAD_ONLY( false );
	return bSceneFxaaEnabled;
}
