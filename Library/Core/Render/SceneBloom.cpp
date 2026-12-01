// SPDX-License-Identifier: MIT
#include "SceneBloom.h"
#include "Library/Math/MathUtils.h"

bool FSceneBloom::IsValid() const
{
	return NMath::IsFinite( Intensity ) && NMath::IsFinite( Threshold ) && Intensity >= 0.0f && Threshold >= 0.0f;
}

FSceneBloom MakeNeutralSceneBloom()
{
	FSceneBloom Bloom;
	Bloom.bEnabled = false;
	return Bloom;
}
