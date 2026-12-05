// SPDX-License-Identifier: MIT
// unsigned __int128 の代わり。CORE-MATH（binary64）が使う演算（四則・シフト・ビット演算・比較）を、64 ビット 2 本で正確に持つ。
#pragma once
#include <stdint.h>
#include <intrin.h>
#include <type_traits>

struct u128
{
	uint64_t Low;
	uint64_t High;

	u128() = default; // 共用体の中に置けるよう、既定の構築は何もしない（自明）
	constexpr u128( unsigned long long Value ) : Low( Value ), High( 0 ) {}
	constexpr u128( unsigned long Value ) : Low( Value ), High( 0 ) {}
	constexpr u128( unsigned int Value ) : Low( Value ), High( 0 ) {}
	constexpr u128( int Value ) : Low( static_cast<uint64_t>( static_cast<int64_t>( Value ) ) ), High( Value < 0 ? ~0ull : 0ull ) {}
	constexpr u128( long Value ) : Low( static_cast<uint64_t>( static_cast<int64_t>( Value ) ) ), High( Value < 0 ? ~0ull : 0ull ) {}
	constexpr u128( long long Value ) : Low( static_cast<uint64_t>( Value ) ), High( Value < 0 ? ~0ull : 0ull ) {}
	constexpr u128( uint64_t InHigh, uint64_t InLow, int ) : Low( InLow ), High( InHigh ) {}
	operator unsigned long long() const { return Low; }
	explicit operator bool() const { return ( Low | High ) != 0; }
};

inline u128 operator+( const u128 &A, const u128 &B )
{
	u128 Result = u128( 0ull );
	const unsigned char Carry = _addcarry_u64( 0, A.Low, B.Low, &Result.Low );
	_addcarry_u64( Carry, A.High, B.High, &Result.High );
	return Result;
}

inline u128 operator-( const u128 &A, const u128 &B )
{
	u128 Result = u128( 0ull );
	const unsigned char Borrow = _subborrow_u64( 0, A.Low, B.Low, &Result.Low );
	_subborrow_u64( Borrow, A.High, B.High, &Result.High );
	return Result;
}

inline u128 operator-( const u128 &A )
{
	return u128() - A;
}

inline u128 operator*( const u128 &A, const u128 &B )
{
	u128 Result = u128( 0ull );
	Result.Low = _umul128( A.Low, B.Low, &Result.High );
	Result.High += A.Low * B.High + A.High * B.Low;
	return Result;
}

inline u128 ShiftLeft128( const u128 &A, int Shift )
{
	if ( Shift == 0 )
	{
		return A;
	}
	u128 Result = u128( 0ull );
	if ( Shift >= 128 )
	{
		return Result;
	}
	if ( Shift >= 64 )
	{
		Result.High = A.Low << ( Shift - 64 );
		return Result;
	}
	Result.High = __shiftleft128( A.Low, A.High, static_cast<unsigned char>( Shift ) );
	Result.Low = A.Low << Shift;
	return Result;
}

inline u128 ShiftRight128( const u128 &A, int Shift )
{
	if ( Shift == 0 )
	{
		return A;
	}
	u128 Result = u128( 0ull );
	if ( Shift >= 128 )
	{
		return Result;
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

inline u128 operator&( const u128 &A, const u128 &B ) { return u128( A.High & B.High, A.Low & B.Low, 0 ); }
inline u128 operator|( const u128 &A, const u128 &B ) { return u128( A.High | B.High, A.Low | B.Low, 0 ); }
inline u128 operator^( const u128 &A, const u128 &B ) { return u128( A.High ^ B.High, A.Low ^ B.Low, 0 ); }
inline u128 operator~( const u128 &A ) { return u128( ~A.High, ~A.Low, 0 ); }
inline bool operator==( const u128 &A, const u128 &B ) { return A.Low == B.Low && A.High == B.High; }
inline bool operator!=( const u128 &A, const u128 &B ) { return !( A == B ); }
inline bool operator<( const u128 &A, const u128 &B ) { return A.High != B.High ? A.High < B.High : A.Low < B.Low; }
inline bool operator>( const u128 &A, const u128 &B ) { return B < A; }
inline bool operator<=( const u128 &A, const u128 &B ) { return !( B < A ); }
inline bool operator>=( const u128 &A, const u128 &B ) { return !( A < B ); }
inline bool operator!( const u128 &A ) { return ( A.Low | A.High ) == 0; }

inline u128 &operator+=( u128 &A, const u128 &B ) { A = A + B; return A; }
inline u128 &operator-=( u128 &A, const u128 &B ) { A = A - B; return A; }
inline u128 &operator*=( u128 &A, const u128 &B ) { A = A * B; return A; }


inline u128 &operator&=( u128 &A, const u128 &B ) { A = A & B; return A; }
inline u128 &operator|=( u128 &A, const u128 &B ) { A = A | B; return A; }
inline u128 &operator^=( u128 &A, const u128 &B ) { A = A ^ B; return A; }
inline u128 &operator++( u128 &A ) { A = A + u128( 1ull ); return A; }

// 整数との混在は、完全一致の候補を作って、曖昧さを避ける
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator+( const u128 &A, T B ) -> decltype( A + u128( B ) ) { return A + u128( B ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator+( T A, const u128 &B ) -> decltype( u128( A ) + B ) { return u128( A ) + B; }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator-( const u128 &A, T B ) -> decltype( A - u128( B ) ) { return A - u128( B ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator-( T A, const u128 &B ) -> decltype( u128( A ) - B ) { return u128( A ) - B; }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator*( const u128 &A, T B ) -> decltype( A * u128( B ) ) { return A * u128( B ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator*( T A, const u128 &B ) -> decltype( u128( A ) * B ) { return u128( A ) * B; }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator&( const u128 &A, T B ) -> decltype( A & u128( B ) ) { return A & u128( B ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator&( T A, const u128 &B ) -> decltype( u128( A ) & B ) { return u128( A ) & B; }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator|( const u128 &A, T B ) -> decltype( A | u128( B ) ) { return A | u128( B ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator|( T A, const u128 &B ) -> decltype( u128( A ) | B ) { return u128( A ) | B; }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator^( const u128 &A, T B ) -> decltype( A ^ u128( B ) ) { return A ^ u128( B ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator^( T A, const u128 &B ) -> decltype( u128( A ) ^ B ) { return u128( A ) ^ B; }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator==( const u128 &A, T B ) -> decltype( A == u128( B ) ) { return A == u128( B ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator==( T A, const u128 &B ) -> decltype( u128( A ) == B ) { return u128( A ) == B; }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator!=( const u128 &A, T B ) -> decltype( A != u128( B ) ) { return A != u128( B ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator!=( T A, const u128 &B ) -> decltype( u128( A ) != B ) { return u128( A ) != B; }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator<( const u128 &A, T B ) -> decltype( A < u128( B ) ) { return A < u128( B ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator<( T A, const u128 &B ) -> decltype( u128( A ) < B ) { return u128( A ) < B; }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator>( const u128 &A, T B ) -> decltype( A > u128( B ) ) { return A > u128( B ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator>( T A, const u128 &B ) -> decltype( u128( A ) > B ) { return u128( A ) > B; }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator<=( const u128 &A, T B ) -> decltype( A <= u128( B ) ) { return A <= u128( B ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator<=( T A, const u128 &B ) -> decltype( u128( A ) <= B ) { return u128( A ) <= B; }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator>=( const u128 &A, T B ) -> decltype( A >= u128( B ) ) { return A >= u128( B ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline auto operator>=( T A, const u128 &B ) -> decltype( u128( A ) >= B ) { return u128( A ) >= B; }

template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline u128 operator<<( const u128 &A, T Shift ) { return ShiftLeft128( A, static_cast<int>( Shift ) ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline u128 operator>>( const u128 &A, T Shift ) { return ShiftRight128( A, static_cast<int>( Shift ) ); }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline u128 &operator<<=( u128 &A, T Shift ) { A = ShiftLeft128( A, static_cast<int>( Shift ) ); return A; }
template<class T, class = typename std::enable_if<std::is_integral<T>::value>::type> inline u128 &operator>>=( u128 &A, T Shift ) { A = ShiftRight128( A, static_cast<int>( Shift ) ); return A; }
inline u128 &operator--( u128 &A ) { A = A - u128( 1ull ); return A; }
inline u128 operator--( u128 &A, int ) { u128 Old = A; A = A - u128( 1ull ); return Old; }
inline u128 operator++( u128 &A, int ) { u128 Old = A; A = A + u128( 1ull ); return Old; }
