// SPDX-License-Identifier: MIT
#include "Library/Math/NativeMath.h"

#include "Library/Core/Types/Numeric.h"

//=============================================================================
// 超越関数: CORE-MATH（VendorModules/CoreMath）の、正しく丸める関数を呼ぶ。
//   元のソースは C++ としてコンパイルしているので、C++ の名前のまま宣言する。
//=============================================================================
float32 cr_sinf( float32 );
float32 cr_cosf( float32 );
float32 cr_tanf( float32 );
float32 cr_asinf( float32 );
float32 cr_acosf( float32 );
float32 cr_atanf( float32 );
float32 cr_atan2f( float32, float32 );
float32 cr_expf( float32 );
float32 cr_logf( float32 );
float32 cr_log2f( float32 );
float32 cr_log10f( float32 );
float32 cr_powf( float32, float32 );
float32 cr_cbrtf( float32 );
float32 cr_hypotf( float32, float32 );
float64 cr_sin( float64 );
float64 cr_cos( float64 );
float64 cr_tan( float64 );
float64 cr_asin( float64 );
float64 cr_acos( float64 );
float64 cr_atan( float64 );
float64 cr_atan2( float64, float64 );
float64 cr_exp( float64 );
float64 cr_log( float64 );
float64 cr_log2( float64 );
float64 cr_log10( float64 );
float64 cr_pow( float64, float64 );
float64 cr_cbrt( float64 );
float64 cr_hypot( float64, float64 );

float32 NNativeMath::Sin( float32 Value ) { return cr_sinf( Value ); }
float64 NNativeMath::Sin( float64 Value ) { return cr_sin( Value ); }
float32 NNativeMath::Cos( float32 Value ) { return cr_cosf( Value ); }
float64 NNativeMath::Cos( float64 Value ) { return cr_cos( Value ); }
float32 NNativeMath::Tan( float32 Value ) { return cr_tanf( Value ); }
float64 NNativeMath::Tan( float64 Value ) { return cr_tan( Value ); }
float32 NNativeMath::Asin( float32 Value ) { return cr_asinf( Value ); }
float64 NNativeMath::Asin( float64 Value ) { return cr_asin( Value ); }
float32 NNativeMath::Acos( float32 Value ) { return cr_acosf( Value ); }
float64 NNativeMath::Acos( float64 Value ) { return cr_acos( Value ); }
float32 NNativeMath::Atan( float32 Value ) { return cr_atanf( Value ); }
float64 NNativeMath::Atan( float64 Value ) { return cr_atan( Value ); }
float32 NNativeMath::Atan2( float32 Y, float32 X ) { return cr_atan2f( Y, X ); }
float64 NNativeMath::Atan2( float64 Y, float64 X ) { return cr_atan2( Y, X ); }

float32 NNativeMath::Exp( float32 Value ) { return cr_expf( Value ); }
float64 NNativeMath::Exp( float64 Value ) { return cr_exp( Value ); }
float32 NNativeMath::Log( float32 Value ) { return cr_logf( Value ); }
float64 NNativeMath::Log( float64 Value ) { return cr_log( Value ); }
float32 NNativeMath::Log2( float32 Value ) { return cr_log2f( Value ); }
float64 NNativeMath::Log2( float64 Value ) { return cr_log2( Value ); }
float32 NNativeMath::Log10( float32 Value ) { return cr_log10f( Value ); }
float64 NNativeMath::Log10( float64 Value ) { return cr_log10( Value ); }
float32 NNativeMath::Pow( float32 Base, float32 Exponent ) { return cr_powf( Base, Exponent ); }
float64 NNativeMath::Pow( float64 Base, float64 Exponent ) { return cr_pow( Base, Exponent ); }

float32 NNativeMath::Cbrt( float32 Value ) { return cr_cbrtf( Value ); }
float64 NNativeMath::Cbrt( float64 Value ) { return cr_cbrt( Value ); }
float32 NNativeMath::Hypot( float32 X, float32 Y ) { return cr_hypotf( X, Y ); }
float64 NNativeMath::Hypot( float64 X, float64 Y ) { return cr_hypot( X, Y ); }

//=============================================================================
// 四捨五入
//=============================================================================
float32 NNativeMath::Round( float32 Value )
{
	// 0 へ丸めた値との差は、正確に求まる（差は 1 未満）。0.5 以上なら、0 から遠い方へ 1 動かす
	const float32 Truncated = NMath::Trunc( Value );
	if ( NMath::Abs( Value - Truncated ) >= 0.5f )
	{
		return Value < 0.0f ? Truncated - 1.0f : Truncated + 1.0f;
	}
	return Truncated;
}

float64 NNativeMath::Round( float64 Value )
{
	const float64 Truncated = NMath::Trunc( Value );
	if ( NMath::Abs( Value - Truncated ) >= 0.5 )
	{
		return Value < 0.0 ? Truncated - 1.0 : Truncated + 1.0;
	}
	return Truncated;
}

//=============================================================================
// 割り算の余り
//   float64 の仮数を、2 進数の筆算のように 1 ビットずつ引いていく。丸めは起きない。
//   float32 は、float64 へ正確に広げて求めた余り（正確な値で、float32 に収まる）を、float32 へ戻す。
//=============================================================================
float64 NNativeMath::Fmod( float64 X, float64 Y )
{
	const uint64 XBits = __builtin_bit_cast( uint64, X );
	const uint64 YBits = __builtin_bit_cast( uint64, Y );
	const uint64 SignBit = XBits & 0x8000000000000000ull;
	const uint64 XMagnitude = XBits & 0x7FFFFFFFFFFFFFFFull;
	const uint64 YMagnitude = YBits & 0x7FFFFFFFFFFFFFFFull;

	// Y が 0 か NaN、X が無限大か NaN は、答えがない（NaN）。NaN の符号と中身は、IEEE 754 が決めていない
	if ( YMagnitude == 0 || YMagnitude > 0x7FF0000000000000ull || XMagnitude >= 0x7FF0000000000000ull )
	{
		return __builtin_bit_cast( float64, 0x7FF8000000000000ull );
	}
	// |X| < |Y| は X のまま、|X| = |Y| は符号つきの 0
	if ( XMagnitude <= YMagnitude )
	{
		return XMagnitude == YMagnitude ? __builtin_bit_cast( float64, SignBit ) : X;
	}

	// 仮数（隠れた 1 を足した 53 ビット）と、指数（最下位ビットの重み）へ分ける。非正規数は、最上位の 1 を 52 ビット目まで寄せる
	int32 XExponent = static_cast<int32>( XMagnitude >> 52 );
	int32 YExponent = static_cast<int32>( YMagnitude >> 52 );
	uint64 XMantissa = XMagnitude & 0x000FFFFFFFFFFFFFull;
	uint64 YMantissa = YMagnitude & 0x000FFFFFFFFFFFFFull;
	if ( XExponent == 0 )
	{
		XExponent = 1;
		while ( ( XMantissa >> 52 ) == 0 )
		{
			XMantissa <<= 1;
			--XExponent;
		}
	}
	else
	{
		XMantissa |= 1ull << 52;
	}
	if ( YExponent == 0 )
	{
		YExponent = 1;
		while ( ( YMantissa >> 52 ) == 0 )
		{
			YMantissa <<= 1;
			--YExponent;
		}
	}
	else
	{
		YMantissa |= 1ull << 52;
	}

	// 指数をそろえながら、引けるときは引く（余りを、Y 未満に保つ）
	for ( ; XExponent > YExponent; --XExponent )
	{
		if ( XMantissa >= YMantissa )
		{
			XMantissa -= YMantissa;
			if ( XMantissa == 0 )
			{
				return __builtin_bit_cast( float64, SignBit );
			}
		}
		XMantissa <<= 1;
	}
	if ( XMantissa >= YMantissa )
	{
		XMantissa -= YMantissa;
		if ( XMantissa == 0 )
		{
			return __builtin_bit_cast( float64, SignBit );
		}
	}

	// 最上位の 1 を 52 ビット目へ寄せる（指数が下がる）
	while ( ( XMantissa >> 52 ) == 0 )
	{
		XMantissa <<= 1;
		--XExponent;
	}

	// 正規数なら指数を戻し、非正規数なら仮数を右へずらす
	uint64 ResultBits;
	if ( XExponent > 0 )
	{
		ResultBits = ( XMantissa & 0x000FFFFFFFFFFFFFull ) | ( static_cast<uint64>( XExponent ) << 52 );
	}
	else
	{
		ResultBits = XMantissa >> ( 1 - XExponent );
	}
	return __builtin_bit_cast( float64, ResultBits | SignBit );
}

float32 NNativeMath::Fmod( float32 X, float32 Y )
{
	return static_cast<float32>( Fmod( static_cast<float64>( X ), static_cast<float64>( Y ) ) );
}

//=============================================================================
// 隣の値
//   符号つきのビット列は、大きさの順に並んでいる。正の数を大きく、負の数を小さくするには、ビット列に 1 を足し、逆なら引く。
//=============================================================================
float32 NNativeMath::NextAfter( float32 X, float32 Target )
{
	if ( NMath::IsNaN( X ) || NMath::IsNaN( Target ) )
	{
		return NMath::IsNaN( X ) ? X : Target;
	}
	if ( X == Target )
	{
		return Target;
	}
	uint32 Bits = __builtin_bit_cast( uint32, X );
	if ( X == 0.0f )
	{
		// 0 の隣は、Target の向きの最小の非正規数
		return __builtin_bit_cast( float32, ( Target < 0.0f ? 0x80000000u : 0u ) | 1u );
	}
	const bool bIncreaseMagnitude = ( X < Target ) == ( X > 0.0f );
	Bits = bIncreaseMagnitude ? Bits + 1u : Bits - 1u;
	return __builtin_bit_cast( float32, Bits );
}

float64 NNativeMath::NextAfter( float64 X, float64 Target )
{
	if ( NMath::IsNaN( X ) || NMath::IsNaN( Target ) )
	{
		return NMath::IsNaN( X ) ? X : Target;
	}
	if ( X == Target )
	{
		return Target;
	}
	uint64 Bits = __builtin_bit_cast( uint64, X );
	if ( X == 0.0 )
	{
		return __builtin_bit_cast( float64, ( Target < 0.0 ? 0x8000000000000000ull : 0ull ) | 1ull );
	}
	const bool bIncreaseMagnitude = ( X < Target ) == ( X > 0.0 );
	Bits = bIncreaseMagnitude ? Bits + 1ull : Bits - 1ull;
	return __builtin_bit_cast( float64, Bits );
}
