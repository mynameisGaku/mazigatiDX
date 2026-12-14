// SPDX-License-Identifier: MIT
#include "SceneExposure.h"
#include "Library/Math/MathUtils.h"

float32 FSceneExposure::GetMultiplier() const
{
	const float32 Steps = NMath::IsFinite( Ev ) ? NMath::Clamp( Ev, MinEv, MaxEv ) : 0.0f;
	return NMath::Pow( 2.0f, Steps );
}

void FSceneExposure::SetCameraEv100( float32 CameraEv100 )
{
	if ( NMath::IsFinite( CameraEv100 ) )
	{
		Ev = NPhotometry::ReferenceEv100 - CameraEv100;
	}
}

float32 FSceneExposure::GetCameraEv100() const
{
	return NPhotometry::ReferenceEv100 - Ev;
}

FSceneExposure MakeNeutralSceneExposure()
{
	FSceneExposure Exposure;
	Exposure.Ev = 0.0f;
	return Exposure;
}

bool FSceneExposure::IsAutomatic() const
{
	return Mode == ESceneExposureMode::Auto || Mode == ESceneExposureMode::Histogram;
}

bool FSceneExposure::IsValid() const
{
	if ( Mode != ESceneExposureMode::Fixed && !IsAutomatic() )
	{
		return false;
	}
	// 片方向ずつ共通速度に戻せる。負の値は既定の −1 だけを許可する。
	const auto IsSpeed = []( float32 Value )
	{
		return Value == -1.0f || ( NMath::IsFinite( Value ) && Value >= 0.0f );
	};
	if ( !IsSpeed( AutoSpeedUp ) || !IsSpeed( AutoSpeedDown ) )
	{
		return false;
	}
	if ( !NMath::IsFinite( AutoLowPercent ) || !NMath::IsFinite( AutoHighPercent ) || AutoLowPercent < 0.0f || AutoHighPercent > 100.0f || AutoHighPercent < AutoLowPercent + MinPercentSpan )
	{
		return false;
	}
	return NMath::IsFinite( Ev ) && NMath::IsFinite( AutoMinEv ) && NMath::IsFinite( AutoMaxEv ) && NMath::IsFinite( AutoKey ) && NMath::IsFinite( AutoSpeed )
		&& AutoMinEv <= AutoMaxEv && AutoKey > 0.0f && AutoSpeed >= 0.0f;
}
