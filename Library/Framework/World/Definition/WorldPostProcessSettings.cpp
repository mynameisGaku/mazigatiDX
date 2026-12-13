// SPDX-License-Identifier: MIT
#include "WorldPostProcessSettings.h"

#include "Library/Core/Types/Numeric.h"

bool FWorldPostProcessSettings::IsValid() const
{
	// 数値の上下限を含み、無限大や数値でない入力を除く。
	const auto InRange = []( float32 Value, float32 Min, float32 Max )
	{
		return NMath::IsFinite( Value ) && Value >= Min && Value <= Max;
	};
	// 片側だけを上書きする場合、もう片側は各視点で既に合成した値を使う。
	if ( bOverrideAutoMinEv && bOverrideAutoMaxEv && AutoMinEv > AutoMaxEv )
	{
		return false;
	}
	if ( !InRange( AutoMinEv, FSceneExposure::MinEv, FSceneExposure::MaxEv ) || !InRange( AutoMaxEv, FSceneExposure::MinEv, FSceneExposure::MaxEv ) || !InRange( AutoKey, MinAutoKey, MaxAutoKey ) || !InRange( AutoSpeed, MinAutoSpeed, MaxAutoSpeed ) )
	{
		return false;
	}
	return InRange( BlendWeight, 0.0f, 1.0f ) && InRange( ExposureEV, -4.0f, 4.0f ) && InRange( Vignette, 0.0f, 1.0f ) && InRange( Desaturation, 0.0f, 1.0f ) && InRange( BloomIntensity, 0.0f, 8.0f ) && InRange( BloomThreshold, 0.0f, 64.0f );
}

bool FWorldPostProcessSettings::HasOverrides() const
{
	return bOverrideExposure || bOverrideVignette || bOverrideDesaturation || bOverrideBloomIntensity || bOverrideBloomThreshold || bOverrideAutoExposure || bOverrideAutoMinEv || bOverrideAutoMaxEv || bOverrideAutoKey || bOverrideAutoSpeed;
}
