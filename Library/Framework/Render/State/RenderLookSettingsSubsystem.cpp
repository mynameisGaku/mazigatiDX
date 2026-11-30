// SPDX-License-Identifier: MIT
#include "RenderLookSettingsSubsystem.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Math/MathUtils.h"

REGISTER_SUBSYSTEM( CRenderLookSettingsSubsystem )

bool CRenderLookSettingsSubsystem::SetSceneExposure( const FSceneExposure& Exposure )
{
	GAME_THREAD_ONLY( false );
	if ( !NMath::IsFinite( Exposure.Ev ) )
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
