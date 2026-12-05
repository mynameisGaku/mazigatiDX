// SPDX-License-Identifier: MIT
#include "Lighting.h"

namespace
{
	// 色合いに明るさ（線形の光の値）を掛けて、拡散光と鏡面反射の色へ入れる。アルファは色合いのまま
	FColor ScaleTint( const FColor& Tint, float32 Linear )
	{
		return FColor( Tint.r * Linear, Tint.g * Linear, Tint.b * Linear, Tint.a );
	}

	// 逆二乗の減衰（距離の 2 乗に比例）にして、光源のすぐそばで無限にならないよう定数項を足す
	void ApplyPhysicalAttenuation( FLight& Light )
	{
		Light.ConstantAttenuation = FLight::PhysicalAttenuationConstant;
		Light.LinearAttenuation = 0.0f;
		Light.QuadraticAttenuation = 1.0f;
	}
}

FLight FLight::MakeDirectionalLux( const FVector3& InDirection, float32 Lux, const FColor& Tint )
{
	return MakeDirectional( InDirection, ScaleTint( Tint, NPhotometry::LuxToLinear( Lux ) ) );
}

FLight FLight::MakePointCandela( const FVector3& InPosition, float32 InRange, float32 Candela, const FColor& Tint )
{
	FLight Light = MakePoint( InPosition, InRange, ScaleTint( Tint, NPhotometry::CandelaToLinear( Candela ) ) );
	ApplyPhysicalAttenuation( Light );
	return Light;
}

FLight FLight::MakePointLumens( const FVector3& InPosition, float32 InRange, float32 Lumens, const FColor& Tint )
{
	return MakePointCandela( InPosition, InRange, NPhotometry::LumensToCandelaPoint( Lumens ), Tint );
}

FLight FLight::MakeSpotCandela( const FVector3& InPosition, const FVector3& InDirection, float32 InOuterAngle, float32 InInnerAngle, float32 InRange, float32 Candela, const FColor& Tint )
{
	FLight Light = MakeSpot( InPosition, InDirection, InOuterAngle, InInnerAngle, InRange, ScaleTint( Tint, NPhotometry::CandelaToLinear( Candela ) ) );
	ApplyPhysicalAttenuation( Light );
	return Light;
}

FLight FLight::MakeSpotLumens( const FVector3& InPosition, const FVector3& InDirection, float32 InOuterAngle, float32 InInnerAngle, float32 InRange, float32 Lumens, const FColor& Tint )
{
	return MakeSpotCandela( InPosition, InDirection, InOuterAngle, InInnerAngle, InRange, NPhotometry::LumensToCandelaSpot( Lumens, InOuterAngle ), Tint );
}
