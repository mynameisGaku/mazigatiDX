// SPDX-License-Identifier: MIT
#include "Lighting.h"

namespace
{
	// 色合いに明るさ（線形の光の値）を掛けて、拡散光と鏡面反射の色へ入れる。アルファは色合いのまま
	FColor ScaleTint( const FColor& Tint, float32 Linear )
	{
		return FColor( Tint.r * Linear, Tint.g * Linear, Tint.b * Linear, Tint.a );
	}

	// 光源の半径（メートル）の 2 乗。小さすぎるときは、下限（FLight::PhysicalAttenuationConstant）。
	// 負・数でない値は -1（減衰が負になって、使えない光（IsValid が false）になる）
	float32 GetRadiusSquared( float32 SourceRadius )
	{
		return SourceRadius >= 0.0f ? NMath::Max( SourceRadius * SourceRadius, FLight::PhysicalAttenuationConstant ) : -1.0f;
	}

	// 逆二乗の減衰 1 / ( 半径² + 距離² ) を、光源の中心で 1 になる形 1 / ( 1 + 距離² / 半径² ) で入れる（色には、その分の 1 / 半径² を、先に掛けておく）。
	// 相対の MakePoint と同じ形で、同じ値の色なら、互換見た目・DxLib・標準見た目のどれでも、同じ見た目になる
	void ApplyPhysicalAttenuation( FLight& Light, float32 RadiusSquared )
	{
		Light.ConstantAttenuation = 1.0f;
		Light.LinearAttenuation = 0.0f;
		Light.QuadraticAttenuation = 1.0f / RadiusSquared;
	}
}

FLight FLight::MakeDirectionalLux( const FVector3& InDirection, float32 Lux, const FColor& Tint )
{
	return MakeDirectional( InDirection, ScaleTint( Tint, NPhotometry::LuxToLinear( Lux ) ) );
}

FLight FLight::MakePointCandela( const FVector3& InPosition, float32 InRange, float32 Candela, const FColor& Tint, float32 InSourceRadius )
{
	const float32 RadiusSquared = GetRadiusSquared( InSourceRadius );
	FLight Light = MakePoint( InPosition, InRange, ScaleTint( Tint, NPhotometry::CandelaToLinear( Candela ) / RadiusSquared ) );
	ApplyPhysicalAttenuation( Light, RadiusSquared );
	return Light;
}

FLight FLight::MakePointLumens( const FVector3& InPosition, float32 InRange, float32 Lumens, const FColor& Tint, float32 InSourceRadius )
{
	return MakePointCandela( InPosition, InRange, NPhotometry::LumensToCandelaPoint( Lumens ), Tint, InSourceRadius );
}

FLight FLight::MakeSpotCandela( const FVector3& InPosition, const FVector3& InDirection, float32 InOuterAngle, float32 InInnerAngle, float32 InRange, float32 Candela, const FColor& Tint, float32 InSourceRadius )
{
	const float32 RadiusSquared = GetRadiusSquared( InSourceRadius );
	FLight Light = MakeSpot( InPosition, InDirection, InOuterAngle, InInnerAngle, InRange, ScaleTint( Tint, NPhotometry::CandelaToLinear( Candela ) / RadiusSquared ) );
	ApplyPhysicalAttenuation( Light, RadiusSquared );
	return Light;
}

FLight FLight::MakeSpotLumens( const FVector3& InPosition, const FVector3& InDirection, float32 InOuterAngle, float32 InInnerAngle, float32 InRange, float32 Lumens, const FColor& Tint, float32 InSourceRadius )
{
	return MakeSpotCandela( InPosition, InDirection, InOuterAngle, InInnerAngle, InRange, NPhotometry::LumensToCandelaSpot( Lumens, InOuterAngle ), Tint, InSourceRadius );
}
