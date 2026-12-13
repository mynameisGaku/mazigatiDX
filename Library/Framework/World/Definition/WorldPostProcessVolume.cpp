// SPDX-License-Identifier: MIT
#include "WorldPostProcessVolume.h"

bool FWorldPostProcessVolume::IsValid() const
{
	if ( !NMath::IsFinite( Priority ) || !NMath::IsFinite( BlendRadius ) || BlendRadius < 0.0f )
	{
		return false;
	}
	if ( !NMath::IsFinite( HalfExtent.x ) || !NMath::IsFinite( HalfExtent.y ) || !NMath::IsFinite( HalfExtent.z ) || HalfExtent.x <= 0.0f || HalfExtent.y <= 0.0f || HalfExtent.z <= 0.0f )
	{
		return false;
	}
	return FWorldPostProcessSettings::IsValid();
}
