// SPDX-License-Identifier: MIT
// CORE-MATH（GCC / Clang 向けの C）を MSVC の C++ で、標準ライブラリ（<cmath> / <fenv.h> / errno）なしで動かすための、強制 include の互換ヘッダー。
#pragma once
#define FORCEINLINE_CM __forceinline

#include <stdint.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <intrin.h>
#include <immintrin.h>

#pragma warning( disable : 4068 4244 4267 4146 4310 4305 4204 4201 4100 4101 4189 4127 4702 4456 4458 4459 4723 4724 4701 4703 4838 4309 )

// ---- GNU の拡張を落とす ----
#define __attribute__( x )
#define __builtin_expect( Expression, Expected ) ( Expression )
#define __builtin_unreachable() __assume( 0 )

namespace cm_compat
{
	union FBits64
	{
		double Value;
		uint64_t Bits;
	};

	union FBits32
	{
		float Value;
		uint32_t Bits;
	};

	inline double ToDouble( uint64_t Bits )
	{
		FBits64 Convert;
		Convert.Bits = Bits;
		return Convert.Value;
	}

	inline uint64_t ToBits( double Value )
	{
		FBits64 Convert;
		Convert.Value = Value;
		return Convert.Bits;
	}

	inline float ToFloat( uint32_t Bits )
	{
		FBits32 Convert;
		Convert.Bits = Bits;
		return Convert.Value;
	}

	inline uint32_t ToBits( float Value )
	{
		FBits32 Convert;
		Convert.Value = Value;
		return Convert.Bits;
	}

	inline double Fabs( double Value )
	{
		return ToDouble( ToBits( Value ) & 0x7FFFFFFFFFFFFFFFull );
	}

	inline float Fabsf( float Value )
	{
		return ToFloat( ToBits( Value ) & 0x7FFFFFFFu );
	}

	inline double Copysign( double Magnitude, double Sign )
	{
		return ToDouble( ( ToBits( Magnitude ) & 0x7FFFFFFFFFFFFFFFull ) | ( ToBits( Sign ) & 0x8000000000000000ull ) );
	}

	inline float Copysignf( float Magnitude, float Sign )
	{
		return ToFloat( ( ToBits( Magnitude ) & 0x7FFFFFFFu ) | ( ToBits( Sign ) & 0x80000000u ) );
	}

	inline double Sqrt( double Value )
	{
		return _mm_cvtsd_f64( _mm_sqrt_sd( _mm_setzero_pd(), _mm_set_sd( Value ) ) );
	}

	// 偶数へ丸める（有限の値）。2^52 以上は、すでに整数
	inline double RoundEven( double Value )
	{
		const double Magic = 6755399441055744.0; // 1.5 * 2^52
		if ( Fabs( Value ) >= 4503599627370496.0 )
		{
			return Value;
		}
		return Copysign( ( Value + Magic ) - Magic, Value );
	}

	// 0 へ向けて切り捨てる（有限の値）
	inline double Trunc( double Value )
	{
		if ( Fabs( Value ) >= 4503599627370496.0 )
		{
			return Value;
		}
		const double Converted = static_cast<double>( _mm_cvttsd_si64( _mm_set_sd( Value ) ) );
		return Copysign( Converted, Value );
	}

	inline double Floor( double Value )
	{
		const double Truncated = Trunc( Value );
		return ( Truncated > Value ) ? Truncated - 1.0 : Truncated;
	}

	// 四捨五入（0.5 は 0 から遠い方へ）
	inline double Round( double Value )
	{
		const double Truncated = Trunc( Value );
		return ( Fabs( Value - Truncated ) >= 0.5 ) ? Truncated + Copysign( 1.0, Value ) : Truncated;
	}

	inline int CountLeadingZeros32( uint32_t Value )
	{
		unsigned long Index;
		_BitScanReverse( &Index, Value );
		return 31 - static_cast<int>( Index );
	}

	inline int CountLeadingZeros64( uint64_t Value )
	{
		unsigned long Index;
		_BitScanReverse64( &Index, Value );
		return 63 - static_cast<int>( Index );
	}

	inline int CountTrailingZeros32( uint32_t Value )
	{
		unsigned long Index;
		_BitScanForward( &Index, Value );
		return static_cast<int>( Index );
	}

	inline int CountTrailingZeros64( uint64_t Value )
	{
		unsigned long Index;
		_BitScanForward64( &Index, Value );
		return static_cast<int>( Index );
	}

	// float の積和（1 回だけ丸める）。double の積は正確なので、和を「奇数への丸め」にして、float へ丸める（二重丸めを避ける）
	inline float Fmaf( float A, float B, float C )
	{
		const double Product = static_cast<double>( A ) * static_cast<double>( B );
		const double Addend = static_cast<double>( C );
		double Sum = Product + Addend;
		const double Virtual = Sum - Product;
		const double Error = ( Product - ( Sum - Virtual ) ) + ( Addend - Virtual );
		if ( Error != 0.0 && Fabs( Sum ) < 1.0e308 )
		{
			uint64_t Bits = ToBits( Sum );
			if ( ( Bits & 1u ) == 0 )
			{
				const bool bSameSign = ( Error > 0.0 ) == ( Sum > 0.0 );
				Bits = bSameSign ? Bits + 1 : Bits - 1;
				Sum = ToDouble( Bits );
			}
		}
		return static_cast<float>( Sum );
	}

	// double の積和（1 回だけ丸める）。FMA3 を持つ CPU はハードウェア、持たない CPU は整数だけの正確な実装（CoreMathFma.cpp）
	extern bool bHasFma3;
	double FmaSoftware( double A, double B, double C );
	FORCEINLINE_CM double Fma( double A, double B, double C )
	{
		if ( bHasFma3 )
		{
			return _mm_cvtsd_f64( _mm_fmadd_sd( _mm_set_sd( A ), _mm_set_sd( B ), _mm_set_sd( C ) ) );
		}
		return FmaSoftware( A, B, C );
	}

	FORCEINLINE_CM float Sqrtf( float A )
	{
		return _mm_cvtss_f32( _mm_sqrt_ss( _mm_set_ss( A ) ) );
	}
	// 四捨五入（0.5 は 0 から遠い方へ）
	FORCEINLINE_CM float Roundf( float A )
	{
		const float Abs = A < 0.0f ? -A : A;
		if ( !( Abs < 8388608.0f ) )
		{
			return A; // 2^23 以上・無限大・NaN は、もう整数（か、NaN）
		}
		const float Truncated = static_cast<float>( static_cast<int>( Abs ) );
		const float Result = ( Abs - Truncated >= 0.5f ) ? Truncated + 1.0f : Truncated;
		return A < 0.0f ? -Result : Result;
	}

	FORCEINLINE_CM bool MulOverflow( uint64_t A, uint64_t B, uint64_t *Result )
	{
		uint64_t High;
		*Result = _umul128( A, B, &High );
		return High != 0;
	}
	FORCEINLINE_CM bool MulOverflow( int64_t A, int64_t B, int64_t *Result )
	{
		int64_t High;
		const int64_t Low = _mul128( A, B, &High );
		*Result = Low;
		return High != ( Low >> 63 );
	}
}
#define __builtin_mul_overflow( a, b, r ) cm_compat::MulOverflow( ( a ), ( b ), ( r ) )
#define __builtin_isnan( x ) ( ( x ) != ( x ) )
#define __builtin_fmin( a, b ) ( ( ( a ) < ( b ) || ( b ) != ( b ) ) ? ( a ) : ( b ) )

#define __builtin_fabs( x ) cm_compat::Fabs( x )
#define __builtin_fabsf( x ) cm_compat::Fabsf( x )
#define __builtin_copysign( x, y ) cm_compat::Copysign( ( x ), ( y ) )
#define __builtin_copysignf( x, y ) cm_compat::Copysignf( ( x ), ( y ) )
#define __builtin_sqrt( x ) cm_compat::Sqrt( x )
#define __builtin_roundeven( x ) cm_compat::RoundEven( x )
#define __builtin_round( x ) cm_compat::Round( x )
#define __builtin_floor( x ) cm_compat::Floor( x )
#define __builtin_clz( x ) cm_compat::CountLeadingZeros32( x )
#define __builtin_clzll( x ) cm_compat::CountLeadingZeros64( x )
#define __builtin_ctz( x ) cm_compat::CountTrailingZeros32( x )
#define __builtin_ctzll( x ) cm_compat::CountTrailingZeros64( x )
#define __builtin_fmaf( a, b, c ) cm_compat::Fmaf( ( a ), ( b ), ( c ) )
#define __builtin_fma( a, b, c ) cm_compat::Fma( ( a ), ( b ), ( c ) )
#define __builtin_inff() cm_compat::ToFloat( 0x7F800000u )
#define __builtin_nanf( x ) cm_compat::ToFloat( 0x7FC00000u )
#define __builtin_fmax( a, b ) ( ( ( a ) > ( b ) || ( b ) != ( b ) ) ? ( a ) : ( b ) )
#define __builtin_fmaxf( a, b ) ( ( ( a ) > ( b ) || ( b ) != ( b ) ) ? ( a ) : ( b ) )
#define __builtin_fminf( a, b ) ( ( ( a ) < ( b ) || ( b ) != ( b ) ) ? ( a ) : ( b ) )

// 診断の表示と、到達しないはずの異常終了は、使わない（ライブラリは、標準出力にも、プロセスの終了にも触れない）
#define printf( ... ) ( (void)0 )
#define exit( Code ) __debugbreak()
#define __builtin_sqrtf( x ) cm_compat::Sqrtf( x )
#define __builtin_roundf( x ) cm_compat::Roundf( x )
