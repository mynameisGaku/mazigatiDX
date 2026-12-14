// SPDX-License-Identifier: MIT
#include "WorldPostProcessSettings.h"

#include "Library/Math/MathUtils.h"

void FWorldPostProcessSettings::ConstrainHistogramRange( float32& LowPercent, float32& HighPercent, bool bKeepLow )
{
	constexpr float32 Span = FSceneExposure::MinPercentSpan; // 端での補間誤差も含め、測光に必要な幅を残す。
	LowPercent = NMath::Clamp( LowPercent, 0.0f, 100.0f - Span );
	HighPercent = NMath::Clamp( HighPercent, Span, 100.0f );
	if ( HighPercent >= LowPercent + Span )
	{
		return;
	}
	if ( bKeepLow )
	{
		HighPercent = LowPercent + Span;
	}
	else
	{
		LowPercent = HighPercent - Span;
		// 引いた幅を足し直すと上限を超える場合だけ、下限を一つ小さい表現可能な値へ寄せる。
		if ( LowPercent + Span > HighPercent )
		{
			LowPercent = NMath::NextAfter( LowPercent, 0.0f );
		}
	}
}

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
	if ( !InRange( AutoLowPercent, 0.0f, 100.0f - FSceneExposure::MinPercentSpan ) || !InRange( AutoHighPercent, FSceneExposure::MinPercentSpan, 100.0f ) )
	{
		return false;
	}
	if ( bOverrideAutoLowPercent && bOverrideAutoHighPercent && AutoHighPercent < AutoLowPercent + FSceneExposure::MinPercentSpan )
	{
		return false;
	}
	if ( !InRange( AutoSpeedUp, MinAutoSpeed, MaxAutoSpeed ) || !InRange( AutoSpeedDown, MinAutoSpeed, MaxAutoSpeed ) )
	{
		return false;
	}
	if ( !InRange( AutoMinEv, FSceneExposure::MinEv, FSceneExposure::MaxEv ) || !InRange( AutoMaxEv, FSceneExposure::MinEv, FSceneExposure::MaxEv ) || !InRange( AutoKey, MinAutoKey, MaxAutoKey ) || !InRange( AutoSpeed, MinAutoSpeed, MaxAutoSpeed ) )
	{
		return false;
	}
	return InRange( BlendWeight, 0.0f, 1.0f ) && InRange( ExposureEV, -4.0f, 4.0f ) && InRange( Vignette, 0.0f, 1.0f ) && InRange( Desaturation, 0.0f, 1.0f ) && InRange( BloomIntensity, 0.0f, 8.0f ) && InRange( BloomThreshold, 0.0f, 64.0f );
}

bool FWorldPostProcessSettings::HasAutoExposureOverrides() const
{
	return bOverrideAutoExposure || bOverrideAutoMinEv || bOverrideAutoMaxEv || bOverrideAutoKey || bOverrideAutoSpeed || bOverrideAutoLowPercent || bOverrideAutoHighPercent || bOverrideAutoSpeedUp || bOverrideAutoSpeedDown || bOverrideMeteringMask;
}

bool FWorldPostProcessSettings::HasOverrides() const
{
	return bOverrideExposure || bOverrideVignette || bOverrideDesaturation || bOverrideBloomIntensity || bOverrideBloomThreshold || HasAutoExposureOverrides();
}
