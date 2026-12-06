// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/CompilerMacros.h"
#include "Library/Core/Types/TypeDefinition.h"

#if defined( _M_X64 ) || defined( __x86_64__ )
	#include <emmintrin.h> // SSE2（x64 の基準。コンパイラの組み込み関数だけで、標準ライブラリではない）
#else
	#error "NSimd は x64 の SSE2 命令を使う。別の CPU（ARM の NEON など）へ移すときは、このヘッダーを差し替える"
#endif

//=============================================================================
// NSimd
//   float32 を 4 つ並べて、同時に計算する薄い包み。命令は SSE2（x64 の全 CPU にある）で、AVX・FMA は使わない。
//   別の命令セット（ARM の NEON など）へ移すときは、このヘッダーだけを差し替える。
//
//   決まり: 足す・引く・掛ける・割る・平方根は、float32 のスカラーと同じ丸めで、ビット列まで同じ結果になる（積和へ合体しない）。
//   だから、スカラーの式を、同じ順序で並べ替えずに置き換えれば、結果は 1 ビットも変わらない。
//   ただし NaN は「NaN になる」ことだけが同じ。NaN どうしを計算すると、どちらの NaN（符号と中身）が残るかは、
//   スカラーのコードでコンパイラーが左右を入れ替えることがあるので、そろわないことがある。
//   Min / Max は、どちらかが NaN なら 2 番目の引数を返す（SSE の命令の決まり）。
//
//   FFloat4 Row = NSimd::Load( Values );
//   FFloat4 Sum = NSimd::Add( NSimd::Mul( NSimd::Splat( X ), Row ), Other );
//=============================================================================
namespace NSimd
{
	// 4 つの float32（レーン 0〜3 = x, y, z, w）
	struct FFloat4
	{
		__m128 Value;
	};

	// 4 つの結果（比べた結果。全ビットが立っているか、立っていないか）
	struct FMask4
	{
		__m128 Value;
	};

	//-------------------------------------------------------------------------
	// 作る・読み書き
	//-------------------------------------------------------------------------
	FORCEINLINE FFloat4 Make( float32 X, float32 Y, float32 Z, float32 W ) { return { _mm_setr_ps( X, Y, Z, W ) }; }
	FORCEINLINE FFloat4 Splat( float32 Scalar ) { return { _mm_set1_ps( Scalar ) }; }
	FORCEINLINE FFloat4 Zero() { return { _mm_setzero_ps() }; }

	// 4 つ読む（位置は 16 バイトにそろっていなくてよい）
	FORCEINLINE FFloat4 Load( const float32* Values ) { return { _mm_loadu_ps( Values ) }; }
	// 4 つ書く（位置は 16 バイトにそろっていなくてよい）
	FORCEINLINE void Store( float32* Values, FFloat4 Vector ) { _mm_storeu_ps( Values, Vector.Value ); }

	FORCEINLINE float32 GetX( FFloat4 Vector ) { return _mm_cvtss_f32( Vector.Value ); }
	FORCEINLINE float32 GetY( FFloat4 Vector ) { return _mm_cvtss_f32( _mm_shuffle_ps( Vector.Value, Vector.Value, _MM_SHUFFLE( 1, 1, 1, 1 ) ) ); }
	FORCEINLINE float32 GetZ( FFloat4 Vector ) { return _mm_cvtss_f32( _mm_shuffle_ps( Vector.Value, Vector.Value, _MM_SHUFFLE( 2, 2, 2, 2 ) ) ); }
	FORCEINLINE float32 GetW( FFloat4 Vector ) { return _mm_cvtss_f32( _mm_shuffle_ps( Vector.Value, Vector.Value, _MM_SHUFFLE( 3, 3, 3, 3 ) ) ); }

	// レーン Index（0〜3）の値を、4 つ全部へ複製する
	template <int32 Index>
	FORCEINLINE FFloat4 Broadcast( FFloat4 Vector )
	{
		static_assert( Index >= 0 && Index < 4, "The lane index must be 0 to 3" );
		return { _mm_shuffle_ps( Vector.Value, Vector.Value, _MM_SHUFFLE( Index, Index, Index, Index ) ) };
	}

	//-------------------------------------------------------------------------
	// 計算（レーンごと）
	//-------------------------------------------------------------------------
	FORCEINLINE FFloat4 Add( FFloat4 A, FFloat4 B ) { return { _mm_add_ps( A.Value, B.Value ) }; }
	FORCEINLINE FFloat4 Sub( FFloat4 A, FFloat4 B ) { return { _mm_sub_ps( A.Value, B.Value ) }; }
	FORCEINLINE FFloat4 Mul( FFloat4 A, FFloat4 B ) { return { _mm_mul_ps( A.Value, B.Value ) }; }
	FORCEINLINE FFloat4 Div( FFloat4 A, FFloat4 B ) { return { _mm_div_ps( A.Value, B.Value ) }; }
	FORCEINLINE FFloat4 Sqrt( FFloat4 A ) { return { _mm_sqrt_ps( A.Value ) }; }
	FORCEINLINE FFloat4 Min( FFloat4 A, FFloat4 B ) { return { _mm_min_ps( A.Value, B.Value ) }; }
	FORCEINLINE FFloat4 Max( FFloat4 A, FFloat4 B ) { return { _mm_max_ps( A.Value, B.Value ) }; }

	// 符号ビットだけを操作する（NaN も -0 も、ビット列の符号だけが変わる）
	FORCEINLINE FFloat4 Abs( FFloat4 A ) { return { _mm_andnot_ps( _mm_set1_ps( -0.0f ), A.Value ) }; }
	FORCEINLINE FFloat4 Negate( FFloat4 A ) { return { _mm_xor_ps( A.Value, _mm_set1_ps( -0.0f ) ) }; }

	//-------------------------------------------------------------------------
	// 比べる・選ぶ
	//-------------------------------------------------------------------------
	FORCEINLINE FMask4 Equal( FFloat4 A, FFloat4 B ) { return { _mm_cmpeq_ps( A.Value, B.Value ) }; }
	FORCEINLINE FMask4 NotEqual( FFloat4 A, FFloat4 B ) { return { _mm_cmpneq_ps( A.Value, B.Value ) }; }
	FORCEINLINE FMask4 Less( FFloat4 A, FFloat4 B ) { return { _mm_cmplt_ps( A.Value, B.Value ) }; }
	FORCEINLINE FMask4 LessEqual( FFloat4 A, FFloat4 B ) { return { _mm_cmple_ps( A.Value, B.Value ) }; }
	FORCEINLINE FMask4 Greater( FFloat4 A, FFloat4 B ) { return { _mm_cmpgt_ps( A.Value, B.Value ) }; }
	FORCEINLINE FMask4 GreaterEqual( FFloat4 A, FFloat4 B ) { return { _mm_cmpge_ps( A.Value, B.Value ) }; }

	// 結果が真のレーンは WhenTrue、偽のレーンは WhenFalse
	FORCEINLINE FFloat4 Select( FMask4 Mask, FFloat4 WhenTrue, FFloat4 WhenFalse )
	{
		return { _mm_or_ps( _mm_and_ps( Mask.Value, WhenTrue.Value ), _mm_andnot_ps( Mask.Value, WhenFalse.Value ) ) };
	}

	// 4 つのレーンの結果を、ビット 0〜3 に詰める（レーン i が真ならビット i）
	FORCEINLINE int32 GetBits( FMask4 Mask ) { return _mm_movemask_ps( Mask.Value ); }
	FORCEINLINE bool AnyTrue( FMask4 Mask ) { return _mm_movemask_ps( Mask.Value ) != 0; }
	FORCEINLINE bool AllTrue( FMask4 Mask ) { return _mm_movemask_ps( Mask.Value ) == 0xF; }

	//-------------------------------------------------------------------------
	// 横の計算
	//-------------------------------------------------------------------------
	// x + y + z + w を、スカラーの式 ( ( x + y ) + z ) + w と同じ順序で足す（結果はスカラーと同じビット列）
	FORCEINLINE float32 SumInOrder( FFloat4 Vector )
	{
		return ( ( GetX( Vector ) + GetY( Vector ) ) + GetZ( Vector ) ) + GetW( Vector );
	}

	// 内積 x * x' + y * y' + z * z' + w * w'（足す順序は SumInOrder と同じ）
	FORCEINLINE float32 Dot4( FFloat4 A, FFloat4 B ) { return SumInOrder( Mul( A, B ) ); }
}
