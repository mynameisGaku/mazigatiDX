// SPDX-License-Identifier: MIT
// 標準ライブラリの <fenv.h> の代わり（SSE の MXCSR を直接使う。丸めは常に最近接）。浮動小数点の例外フラグを読む関数だけを持つ
#pragma once
#include <xmmintrin.h>
#define FE_TONEAREST 0
#define FE_DOWNWARD 1
#define FE_UPWARD 2
#define FE_TOWARDZERO 3
#define FE_INVALID 0x01
#define FE_DIVBYZERO 0x04
#define FE_OVERFLOW 0x08
#define FE_UNDERFLOW 0x10
#define FE_INEXACT 0x20
#define FE_ALL_EXCEPT 0x3D
typedef unsigned int fenv_t;
typedef unsigned int fexcept_t;
inline int fegetround( void ) { return FE_TONEAREST; }
inline int fetestexcept( int Mask ) { return static_cast<int>( _mm_getcsr() ) & Mask & FE_ALL_EXCEPT; }
inline int feclearexcept( int Mask ) { _mm_setcsr( _mm_getcsr() & ~static_cast<unsigned int>( Mask & FE_ALL_EXCEPT ) ); return 0; }
inline int feraiseexcept( int Mask ) { _mm_setcsr( _mm_getcsr() | static_cast<unsigned int>( Mask & FE_ALL_EXCEPT ) ); return 0; }
inline int fegetenv( fenv_t *Env ) { *Env = _mm_getcsr(); return 0; }
inline int fesetenv( const fenv_t *Env ) { _mm_setcsr( *Env ); return 0; }
inline int feholdexcept( fenv_t *Env ) { *Env = _mm_getcsr(); _mm_setcsr( ( *Env & ~0x3Fu ) | 0x1F80u ); return 0; }
inline int feupdateenv( const fenv_t *Env ) { const unsigned int Raised = _mm_getcsr() & 0x3Fu; _mm_setcsr( *Env | Raised ); return 0; }
inline int fegetexceptflag( fexcept_t *Flag, int Mask ) { *Flag = static_cast<unsigned int>( _mm_getcsr() ) & static_cast<unsigned int>( Mask & FE_ALL_EXCEPT ); return 0; }
inline int fesetexceptflag( const fexcept_t *Flag, int Mask )
{
	const unsigned int Bits = static_cast<unsigned int>( Mask & FE_ALL_EXCEPT );
	_mm_setcsr( ( _mm_getcsr() & ~Bits ) | ( *Flag & Bits ) );
	return 0;
}
