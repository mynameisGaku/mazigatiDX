// SPDX-License-Identifier: MIT
#include "WorldProperty.h"

#include "Library/Core/Types/Numeric.h"

bool NWorldProperty::Normalize( FWorldProp& Value, EWorldPropType Type, float64 Min, float64 Max )
{
	if ( Value.Type != Type && !( Type == EWorldPropType::Float && Value.Type == EWorldPropType::Int ) )
	{
		return false;
	}
	switch ( Type )
	{
	case EWorldPropType::Bool:
		return true;
	case EWorldPropType::Vector3:
		return NMath::IsFinite( Value.VectorValue.x ) && NMath::IsFinite( Value.VectorValue.y ) && NMath::IsFinite( Value.VectorValue.z );
	case EWorldPropType::Int:
	{
		if ( !( Min <= Max && Min >= TNumericLimits<int32>::Min() && Max <= TNumericLimits<int32>::Max() ) || static_cast<int32>( Min ) != Min || static_cast<int32>( Max ) != Max )
		{
			return false;
		}
		Value.IntValue = NMath::Clamp( Value.IntValue, static_cast<int64>( Min ), static_cast<int64>( Max ) );
		return true;
	}
	case EWorldPropType::Float:
	{
		const float64 Number = Value.Type == EWorldPropType::Int ? static_cast<float64>( Value.IntValue ) : Value.FloatValue; // JSON の整数表記も小数の入力として扱う。
		if ( !NMath::IsFinite( Number ) || !( Min <= Max && Min >= TNumericLimits<float32>::Lowest() && Max <= TNumericLimits<float32>::Max() ) )
		{
			return false;
		}
		Value.Type = EWorldPropType::Float;
		Value.FloatValue = static_cast<float32>( NMath::Clamp( Number, Min, Max ) );
		return true;
	}
	default:
		return false;
	}
}
