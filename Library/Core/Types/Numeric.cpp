// SPDX-License-Identifier: MIT
#include "Library/Core/Types/Numeric.h"

//=============================================================================
// 切り捨て・切り上げ・0 へ丸め
//   IEEE 754 のビット列を直接操作する。仮数のうち、小数部にあたる下位ビットを 0 にすれば、0 へ丸めた値になる。
//   丸めは正確な操作（どの入力でも、正確な値と同じ答え）。
//=============================================================================

float32 NMath::Trunc( float32 Value )
{
	const uint32 Bits = __builtin_bit_cast( uint32, Value );
	const int32 BiasedExponent = static_cast<int32>( ( Bits >> 23 ) & 0xFFu );

	// 指数が 150 以上（2^23 以上）なら、もう整数。無限大と NaN も、そのまま返す
	if ( BiasedExponent >= 150 )
	{
		return Value;
	}
	// 1 未満（指数が 127 未満）は、符号つきの 0
	if ( BiasedExponent < 127 )
	{
		return __builtin_bit_cast( float32, Bits & 0x80000000u );
	}
	const uint32 FractionMask = 0x007FFFFFu >> ( BiasedExponent - 127 );
	return __builtin_bit_cast( float32, Bits & ~FractionMask );
}

float64 NMath::Trunc( float64 Value )
{
	const uint64 Bits = __builtin_bit_cast( uint64, Value );
	const int32 BiasedExponent = static_cast<int32>( ( Bits >> 52 ) & 0x7FFull );

	// 指数が 1075 以上（2^52 以上）なら、もう整数。無限大と NaN も、そのまま返す
	if ( BiasedExponent >= 1075 )
	{
		return Value;
	}
	// 1 未満（指数が 1023 未満）は、符号つきの 0
	if ( BiasedExponent < 1023 )
	{
		return __builtin_bit_cast( float64, Bits & 0x8000000000000000ull );
	}
	const uint64 FractionMask = 0x000FFFFFFFFFFFFFull >> ( BiasedExponent - 1023 );
	return __builtin_bit_cast( float64, Bits & ~FractionMask );
}

float32 NMath::Floor( float32 Value )
{
	const float32 Truncated = Trunc( Value );
	// 負で小数部があるときだけ、0 へ丸めた値のほうが大きい（NaN は比較が偽なので、そのまま返る）
	return Value < Truncated ? Truncated - 1.0f : Truncated;
}

float64 NMath::Floor( float64 Value )
{
	const float64 Truncated = Trunc( Value );
	return Value < Truncated ? Truncated - 1.0 : Truncated;
}

float32 NMath::Ceil( float32 Value )
{
	const float32 Truncated = Trunc( Value );
	// 正で小数部があるときだけ、0 へ丸めた値のほうが小さい。-0.5 は、0 へ丸めた -0.0 のまま返る
	return Value > Truncated ? Truncated + 1.0f : Truncated;
}

float64 NMath::Ceil( float64 Value )
{
	const float64 Truncated = Trunc( Value );
	return Value > Truncated ? Truncated + 1.0 : Truncated;
}
