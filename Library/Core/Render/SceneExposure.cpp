// SPDX-License-Identifier: MIT
#include "SceneExposure.h"
#include "Library/Math/MathUtils.h"

float32 FSceneExposure::GetMultiplier() const
{
	const float32 Steps = NMath::IsFinite( Ev ) ? NMath::Clamp( Ev, MinEv, MaxEv ) : 0.0f;
	return NMath::Pow( 2.0f, Steps );
}
