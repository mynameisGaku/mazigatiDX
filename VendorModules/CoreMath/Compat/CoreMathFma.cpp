// SPDX-License-Identifier: MIT
// double の積和（a * b + c を、1 回だけ丸める）。FMA3 を持つ CPU はハードウェア、持たない CPU は、整数だけの正確な実装。
#include <immintrin.h>
#include <intrin.h>
#include <stdint.h>

namespace
{
	bool DetectFma3()
	{
		int Info[4] = {};
		__cpuid( Info, 1 );
		const bool bFma = ( Info[2] & ( 1 << 12 ) ) != 0;
		const bool bOsXSave = ( Info[2] & ( 1 << 27 ) ) != 0;
		const bool bAvx = ( Info[2] & ( 1 << 28 ) ) != 0;
		if ( !bFma || !bOsXSave || !bAvx )
		{
			return false;
		}
		return ( _xgetbv( 0 ) & 6 ) == 6; // XMM と YMM の状態を OS が保存する
	}

	struct FU128
	{
		uint64_t Low;
		uint64_t High;
	};

	FU128 ShiftLeft( FU128 Value, int Shift )
	{
		if ( Shift == 0 )
		{
			return Value;
		}
		if ( Shift >= 128 )
		{
			return { 0, 0 };
		}
		if ( Shift >= 64 )
		{
			return { 0, Value.Low << ( Shift - 64 ) };
		}
		return { Value.Low << Shift, ( Value.High << Shift ) | ( Value.Low >> ( 64 - Shift ) ) };
	}

	// 右へずらして、落ちた下位に 1 があれば、最下位ビットに 1 を足し込む（jam）
	FU128 ShiftRightJam( FU128 Value, int Shift )
	{
		if ( Shift == 0 )
		{
			return Value;
		}
		FU128 Result;
		bool bLost;
		if ( Shift >= 128 )
		{
			bLost = ( Value.Low | Value.High ) != 0;
			Result = { 0, 0 };
		}
		else if ( Shift >= 64 )
		{
			const int Extra = Shift - 64;
			bLost = Value.Low != 0 || ( Extra > 0 && ( Value.High & ( ( 1ull << Extra ) - 1 ) ) != 0 );
			Result = { Extra == 0 ? Value.High : ( Value.High >> Extra ), 0 };
		}
		else
		{
			bLost = ( Value.Low & ( ( 1ull << Shift ) - 1 ) ) != 0;
			Result = { ( Value.Low >> Shift ) | ( Value.High << ( 64 - Shift ) ), Value.High >> Shift };
		}
		if ( bLost )
		{
			Result.Low |= 1;
		}
		return Result;
	}

	int TopBit( FU128 Value ) // 最上位の 1 の位置（0 は -1）
	{
		unsigned long Index;
		if ( Value.High != 0 )
		{
			_BitScanReverse64( &Index, Value.High );
			return 64 + static_cast<int>( Index );
		}
		if ( Value.Low != 0 )
		{
			_BitScanReverse64( &Index, Value.Low );
			return static_cast<int>( Index );
		}
		return -1;
	}

	bool IsLess( FU128 A, FU128 B )
	{
		return A.High != B.High ? A.High < B.High : A.Low < B.Low;
	}

	FU128 Add( FU128 A, FU128 B, bool &bCarry )
	{
		FU128 Result;
		const unsigned char Carry0 = _addcarry_u64( 0, A.Low, B.Low, &Result.Low );
		bCarry = _addcarry_u64( Carry0, A.High, B.High, &Result.High ) != 0;
		return Result;
	}

	FU128 Sub( FU128 A, FU128 B ) // A >= B
	{
		FU128 Result;
		const unsigned char Borrow0 = _subborrow_u64( 0, A.Low, B.Low, &Result.Low );
		_subborrow_u64( Borrow0, A.High, B.High, &Result.High );
		return Result;
	}

	double ToDouble( uint64_t Bits )
	{
		union
		{
			uint64_t U;
			double D;
		} Convert;
		Convert.U = Bits;
		return Convert.D;
	}

	uint64_t ToBits( double Value )
	{
		union
		{
			uint64_t U;
			double D;
		} Convert;
		Convert.D = Value;
		return Convert.U;
	}

	// 有限で 0 でない double を、整数の仮数（53 ビットへ正規化）・指数（最下位ビットの重み）・符号へ分ける
	void Decompose( double Value, uint64_t &Mantissa, int &Exponent, bool &bNegative )
	{
		const uint64_t Bits = ToBits( Value );
		bNegative = ( Bits >> 63 ) != 0;
		const int Biased = static_cast<int>( ( Bits >> 52 ) & 0x7FF );
		const uint64_t Fraction = Bits & 0xFFFFFFFFFFFFFull;
		if ( Biased == 0 )
		{
			Exponent = -1074;
			Mantissa = Fraction;
			unsigned long Index;
			_BitScanReverse64( &Index, Mantissa );
			const int Shift = 52 - static_cast<int>( Index );
			Mantissa <<= Shift;
			Exponent -= Shift;
		}
		else
		{
			Mantissa = Fraction | ( 1ull << 52 );
			Exponent = Biased - 1075;
		}
	}

	double FmaSoftwareImpl( double A, double B, double C )
	{
		const uint64_t AbsMask = 0x7FFFFFFFFFFFFFFFull;
		const bool bAFinite = ( ToBits( A ) & AbsMask ) < 0x7FF0000000000000ull;
		const bool bBFinite = ( ToBits( B ) & AbsMask ) < 0x7FF0000000000000ull;
		const bool bCFinite = ( ToBits( C ) & AbsMask ) < 0x7FF0000000000000ull;
		if ( bAFinite && bBFinite && !bCFinite )
		{
			return C; // 積は有限（正確）なので、無限大・NaN の C がそのまま結果
		}
		if ( !bAFinite || !bBFinite || ( ToBits( A ) & AbsMask ) == 0 || ( ToBits( B ) & AbsMask ) == 0 )
		{
			return A * B + C; // 積が無限大・NaN・0（和は、1 回の丸め）
		}
		if ( ( ToBits( C ) & AbsMask ) == 0 )
		{
			return A * B; // 積の丸め 1 回
		}
		uint64_t MantissaA, MantissaB, MantissaC;
		int ExponentA, ExponentB, ExponentC;
		bool bNegA, bNegB, bNegC;
		Decompose( A, MantissaA, ExponentA, bNegA );
		Decompose( B, MantissaB, ExponentB, bNegB );
		Decompose( C, MantissaC, ExponentC, bNegC );

		// 積: 正確な 106 ビット。最上位を 127 ビット目へ
		FU128 Product;
		Product.Low = _umul128( MantissaA, MantissaB, &Product.High );
		int ProductExponent = ExponentA + ExponentB; // Product の最下位ビットの重み
		const bool bNegP = bNegA != bNegB;
		{
			const int Top = TopBit( Product );
			const int Shift = 127 - Top;
			Product = ShiftLeft( Product, Shift );
			ProductExponent -= Shift;
		}
		FU128 Addend = ShiftLeft( FU128{ MantissaC, 0 }, 127 - 52 );
		const int AddendExponent = ExponentC - ( 127 - 52 );

		// 先頭ビットの重みが大きい方を基準にして、もう一方を右へずらす
		const int LeadP = ProductExponent + 127;
		const int LeadC = AddendExponent + 127;
		int ResultExponent;
		if ( LeadP >= LeadC )
		{
			Addend = ShiftRightJam( Addend, LeadP - LeadC );
			ResultExponent = ProductExponent;
		}
		else
		{
			Product = ShiftRightJam( Product, LeadC - LeadP );
			ResultExponent = AddendExponent;
		}

		FU128 Sum;
		bool bNegative;
		bool bCarry = false;
		if ( bNegP == bNegC )
		{
			Sum = Add( Product, Addend, bCarry );
			bNegative = bNegP;
			if ( bCarry )
			{
				Sum = ShiftRightJam( Sum, 1 );
				Sum.High |= 1ull << 63;
				ResultExponent += 1;
			}
		}
		else
		{
			if ( IsLess( Product, Addend ) )
			{
				Sum = Sub( Addend, Product );
				bNegative = bNegC;
			}
			else
			{
				Sum = Sub( Product, Addend );
				bNegative = bNegP;
			}
			if ( Sum.Low == 0 && Sum.High == 0 )
			{
				return 0.0; // 丸めは最近接なので、+0
			}
		}

		// 正規化
		{
			const int Top = TopBit( Sum );
			const int Shift = 127 - Top;
			Sum = ShiftLeft( Sum, Shift );
			ResultExponent -= Shift;
		}
		// Sum の先頭ビット（127）の重みは 2^(ResultExponent + 127)
		int LeadExponent = ResultExponent + 127;
		int Keep = 53; // 残す仮数のビット数
		if ( LeadExponent < -1022 )
		{
			Keep = 53 - ( -1022 - LeadExponent );
		}
		const uint64_t SignBit = bNegative ? 0x8000000000000000ull : 0;
		if ( Keep <= 0 )
		{
			// 最小の非正規数の半分以下: 半分より大きければ最小の非正規数、ちょうど半分以下は 0（偶数へ）
			const bool bAboveHalf = Keep == 0 && ( Sum.High > ( 1ull << 63 ) || ( Sum.High == ( 1ull << 63 ) && Sum.Low != 0 ) );
			return ToDouble( SignBit | ( bAboveHalf ? 1ull : 0ull ) );
		}
		const int Drop = 128 - Keep;
		uint64_t Mantissa = ( Drop >= 64 ) ? ( Sum.High >> ( Drop - 64 ) ) : ( ( Sum.High << ( 64 - Drop ) ) | ( Sum.Low >> Drop ) );
		FU128 Remainder; // 落ちる部分
		if ( Drop >= 64 )
		{
			const int Extra = Drop - 64;
			Remainder = { Sum.Low, Extra == 0 ? 0ull : ( Sum.High & ( ( 1ull << Extra ) - 1 ) ) };
		}
		else
		{
			Remainder = { Sum.Low & ( ( 1ull << Drop ) - 1 ), 0 };
		}
		const FU128 Half = ShiftLeft( FU128{ 1, 0 }, Drop - 1 );
		bool bRoundUp = false;
		if ( IsLess( Half, Remainder ) )
		{
			bRoundUp = true;
		}
		else if ( Remainder.Low == Half.Low && Remainder.High == Half.High )
		{
			bRoundUp = ( Mantissa & 1 ) != 0;
		}
		if ( bRoundUp )
		{
			++Mantissa;
		}
		if ( LeadExponent >= -1022 )
		{
			if ( Mantissa >= ( 1ull << 53 ) )
			{
				Mantissa >>= 1;
				++LeadExponent;
			}
			const int BiasedExponent = LeadExponent + 1023;
			if ( BiasedExponent >= 2047 )
			{
				return ToDouble( SignBit | 0x7FF0000000000000ull );
			}
			return ToDouble( SignBit | ( static_cast<uint64_t>( BiasedExponent ) << 52 ) | ( Mantissa & 0xFFFFFFFFFFFFFull ) );
		}
		// 非正規数（Mantissa が 2^52 に繰り上がれば、最小の正規数のビット列になる）
		return ToDouble( SignBit | Mantissa );
	}
}

namespace cm_compat
{
	bool bHasFma3 = DetectFma3();

	double FmaSoftware( double A, double B, double C )
	{
		return ::FmaSoftwareImpl( A, B, C );
	}
}
