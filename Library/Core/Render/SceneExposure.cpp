// SPDX-License-Identifier: MIT
#include "SceneExposure.h"
#include "Library/Math/MathUtils.h"

float32 FSceneExposure::GetMultiplier() const
{
	const float32 Steps = NMath::IsFinite( Ev ) ? NMath::Clamp( Ev, MinEv, MaxEv ) : 0.0f;
	return NMath::Pow( 2.0f, Steps );
}

FSceneExposure MakeNeutralSceneExposure()
{
	FSceneExposure Exposure;
	Exposure.Ev = 0.0f;
	return Exposure;
}

bool FSceneExposure::IsValid() const
{
	return NMath::IsFinite( Ev ) && NMath::IsFinite( AutoMinEv ) && NMath::IsFinite( AutoMaxEv ) && NMath::IsFinite( AutoKey ) && NMath::IsFinite( AutoSpeed )
		&& AutoMinEv <= AutoMaxEv && AutoKey > 0.0f && AutoSpeed >= 0.0f;
}
