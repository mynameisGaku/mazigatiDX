// SPDX-License-Identifier: MIT
// unsigned __int128 の代わり（CORE-MATH の引数の縮約が使う、掛け算・足し算・64 ビットの右シフトだけ）。
#pragma once
#include <stdint.h>
#include <intrin.h>

struct u128
{
	uint64_t Low;
	uint64_t High;

	u128() : Low( 0 ), High( 0 ) {}
	u128( uint64_t Value ) : Low( Value ), High( 0 ) {}
	operator uint64_t() const { return Low; }
	operator int() const { return static_cast<int>( Low ); }
};

inline u128 operator*( const u128 &A, uint64_t B )
{
	u128 Result;
	Result.Low = _umul128( A.Low, B, &Result.High );
	Result.High += A.High * B;
	return Result;
}

inline u128 &operator+=( u128 &A, const u128 &B )
{
	const unsigned char Carry = _addcarry_u64( 0, A.Low, B.Low, &A.Low );
	_addcarry_u64( Carry, A.High, B.High, &A.High );
	return A;
}

inline u128 operator>>( const u128 &A, int Shift )
{
	u128 Result;
	if ( Shift == 0 )
	{
		return A;
	}
	if ( Shift >= 64 )
	{
		Result.Low = A.High >> ( Shift - 64 );
		return Result;
	}
	Result.Low = __shiftright128( A.Low, A.High, static_cast<unsigned char>( Shift ) );
	Result.High = A.High >> Shift;
	return Result;
}
