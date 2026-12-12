// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/CompilerMacros.h"
#include "Library/Core/Types/TypeDefinition.h"

#if defined( _M_X64 ) || defined( __x86_64__ )
	#include <emmintrin.h> // SSE2（x64 では必ずある）。平方根の命令のため
#elif defined( _M_ARM64 ) && !defined( __clang__ )
	#include <arm64_neon.h> // MSVC の ARM64 用平方根命令。
#elif !defined( __clang__ ) && !defined( __GNUC__ )
	#include <math.h> // 平方根の組み込み関数を持たない環境用。
#endif

//=============================================================================
// ネイティブの数学関数。NMath（MathUtils.h）の実装の土台。
//
//   超越関数（Sin / Cos / Tan / Asin / Acos / Atan / Atan2 / Exp / Log / Log2 / Log10 / Pow / Cbrt / Hypot）:
//     CORE-MATH（VendorModules/CoreMath）。float32 も float64 も、どんな入力でも、答えが「正確な値を最近接へ丸めたもの」
//     と同じ（誤差は 0.5 ULP 以下）。標準ライブラリは、入力の 0.1〜5% で最後の 1 ビットがずれる。
//     例外は 1 つだけ: Atan2（float64）の、上流の CORE-MATH がプロセスを止める最難ケースのうち 2 件は、正しい丸めより
//     1 ULP 小さい（止めずに丸めるため。入力は VendorModules/CoreMath/BUILD_NOTES.md）。
//     特別な入力（NaN・無限大・0・負の数）の答えは、C99 / IEEE 754 の決まりと同じ。
//
//   Sqrt: CPU とコンパイラに合わせて IEEE 754 の平方根を選ぶ。
//   Round / Fmod / NextAfter: ビット列の操作だけ。どの入力でも正確な値と同じ答え。
//=============================================================================
namespace NNativeMath
{
	// 単精度・倍精度の平方根。負の数は NaN、負のゼロは符号を保つ。
#if defined( _M_X64 ) || defined( __x86_64__ )
	FORCEINLINE float32 Sqrt( float32 Value ) { return _mm_cvtss_f32( _mm_sqrt_ss( _mm_set_ss( Value ) ) ); }
	FORCEINLINE float64 Sqrt( float64 Value ) { return _mm_cvtsd_f64( _mm_sqrt_sd( _mm_setzero_pd(), _mm_set_sd( Value ) ) ); }
#elif defined( _M_ARM64 ) && !defined( __clang__ )
	FORCEINLINE float32 Sqrt( float32 Value ) { return vget_lane_f32( vsqrt_f32( vdup_n_f32( Value ) ), 0 ); }
	FORCEINLINE float64 Sqrt( float64 Value ) { return vget_lane_f64( vsqrt_f64( vdup_n_f64( Value ) ), 0 ); }
#elif defined( __clang__ ) || defined( __GNUC__ )
	FORCEINLINE float32 Sqrt( float32 Value ) { return __builtin_sqrtf( Value ); }
	FORCEINLINE float64 Sqrt( float64 Value ) { return __builtin_sqrt( Value ); }
#else
	FORCEINLINE float32 Sqrt( float32 Value ) { return ::sqrtf( Value ); }
	FORCEINLINE float64 Sqrt( float64 Value ) { return ::sqrt( Value ); }
#endif

	float32 Sin( float32 Value );
	float64 Sin( float64 Value );
	float32 Cos( float32 Value );
	float64 Cos( float64 Value );
	float32 Tan( float32 Value );
	float64 Tan( float64 Value );
	float32 Asin( float32 Value );
	float64 Asin( float64 Value );
	float32 Acos( float32 Value );
	float64 Acos( float64 Value );
	float32 Atan( float32 Value );
	float64 Atan( float64 Value );
	float32 Atan2( float32 Y, float32 X );
	float64 Atan2( float64 Y, float64 X );

	float32 Exp( float32 Value );
	float64 Exp( float64 Value );
	float32 Log( float32 Value );
	float64 Log( float64 Value );
	float32 Log2( float32 Value );
	float64 Log2( float64 Value );
	float32 Log10( float32 Value );
	float64 Log10( float64 Value );
	float32 Pow( float32 Base, float32 Exponent );
	float64 Pow( float64 Base, float64 Exponent );

	float32 Cbrt( float32 Value );
	float64 Cbrt( float64 Value );
	float32 Hypot( float32 X, float32 Y );
	float64 Hypot( float64 X, float64 Y );

	// 四捨五入（0.5 は 0 から遠い方へ）
	float32 Round( float32 Value );
	float64 Round( float64 Value );

	// 割り算の余り（符号は X と同じ。Y が 0・X が無限大は NaN）。丸め誤差なしの正確な値
	float32 Fmod( float32 X, float32 Y );
	float64 Fmod( float64 X, float64 Y );

	// X から Target の向きに、表せる隣の値（Target が X と同じなら Target）
	float32 NextAfter( float32 X, float32 Target );
	float64 NextAfter( float64 X, float64 Target );
}
