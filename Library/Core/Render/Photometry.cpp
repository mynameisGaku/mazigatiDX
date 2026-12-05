// SPDX-License-Identifier: MIT
#include "Photometry.h"

#include "Library/Math/MathConstants.h"
#include "Library/Math/MathUtils.h"

float32 NPhotometry::GetExposureScale( float32 Ev100 )
{
	if ( !NMath::IsFinite( Ev100 ) )
	{
		return 0.0f;
	}
	return 1.0f / ( ExposureConstant * NMath::Pow( 2.0f, Ev100 ) );
}

float32 NPhotometry::GetReferenceExposureScale()
{
	return GetExposureScale( ReferenceEv100 );
}

float32 NPhotometry::LuxToLinear( float32 Lux )
{
	return Lux * GetReferenceExposureScale() / NMath::PI;
}

float32 NPhotometry::LinearToLux( float32 Linear )
{
	return Linear * NMath::PI / GetReferenceExposureScale();
}

float32 NPhotometry::CandelaToLinear( float32 Candela )
{
	return LuxToLinear( Candela ); // 距離 1 メートルでの照度 = 光度
}

float32 NPhotometry::LinearToCandela( float32 Linear )
{
	return LinearToLux( Linear );
}

float32 NPhotometry::LumensToCandelaPoint( float32 Lumens )
{
	return Lumens / ( 4.0f * NMath::PI );
}

float32 NPhotometry::CandelaToLumensPoint( float32 Candela )
{
	return Candela * ( 4.0f * NMath::PI );
}

namespace
{
	// 円錐の立体角。全角が使えなければ 0
	float32 GetConeSolidAngle( float32 OuterAngle )
	{
		if ( !NMath::IsFinite( OuterAngle ) || OuterAngle <= 0.0f || OuterAngle > NMath::PI )
		{
			return 0.0f;
		}
		return 2.0f * NMath::PI * ( 1.0f - NMath::Cos( OuterAngle * 0.5f ) );
	}
}

float32 NPhotometry::LumensToCandelaSpot( float32 Lumens, float32 OuterAngle )
{
	const float32 SolidAngle = GetConeSolidAngle( OuterAngle );
	return SolidAngle > 0.0f ? Lumens / SolidAngle : 0.0f;
}

float32 NPhotometry::CandelaToLumensSpot( float32 Candela, float32 OuterAngle )
{
	return Candela * GetConeSolidAngle( OuterAngle );
}

float32 NPhotometry::NitsToLinear( float32 Nits )
{
	return Nits * GetReferenceExposureScale();
}

float32 NPhotometry::LinearToNits( float32 Linear )
{
	return Linear / GetReferenceExposureScale();
}
