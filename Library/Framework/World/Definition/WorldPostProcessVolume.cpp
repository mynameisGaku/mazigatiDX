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
	if ( !NMath::IsFinite( BlendWeight ) || !NMath::IsFinite( ExposureEV ) || !NMath::IsFinite( Vignette ) || !NMath::IsFinite( Desaturation ) )
	{
		return false;
	}
	return BlendWeight >= 0.0f && BlendWeight <= 1.0f && ExposureEV >= -4.0f && ExposureEV <= 4.0f && Vignette >= 0.0f && Vignette <= 1.0f && Desaturation >= 0.0f && Desaturation <= 1.0f;
}
