// SPDX-License-Identifier: MIT
#include "SceneMeteringMask.h"
#include "Library/Core/Collection/ArrayView.h"
#include "Library/Math/Color.h"
#include "Library/Math/MathUtils.h"

uint8 FSceneMeteringMask::GetWeight( int32 X, int32 Y ) const
{
	if ( X < 0 || X >= Size || Y < 0 || Y >= Size )
	{
		return 0;
	}
	const int32 Index = Y * Size + X; // 先頭から数えた点の位置。
	return static_cast<uint8>( Packed[Index / 4] >> ( 8 * ( Index % 4 ) ) );
}

void FSceneMeteringMask::SetWeight( int32 X, int32 Y, uint8 Weight )
{
	if ( X < 0 || X >= Size || Y < 0 || Y >= Size )
	{
		return;
	}
	const int32 Index = Y * Size + X; // 書き換える 1 バイトの位置。
	const int32 Shift = 8 * ( Index % 4 ); // 同じ整数の中にある他の 3 点を保つ。
	uint32& Word = Packed[Index / 4]; // 設定する点を含む 4 点。
	Word = ( Word & ~( 0xffu << Shift ) ) | ( static_cast<uint32>( Weight ) << Shift );
}

void FSceneMeteringMask::SetUniform( uint8 Weight )
{
	for ( uint32& Word : Packed )
	{
		Word = 0x01010101u * Weight;
	}
}

void FSceneMeteringMask::SetCenterWeighted()
{
	for ( int32 Y = 0; Y < Size; ++Y )
	{
		for ( int32 X = 0; X < Size; ++X )
		{
			const float32 U = ( 2.0f * X + 1.0f ) / Size - 1.0f; // 画面中央を原点にした横位置。
			const float32 V = ( 2.0f * Y + 1.0f ) / Size - 1.0f; // 画面中央を原点にした縦位置。
			const float32 T = NMath::Clamp( ( 1.0f - U * U - V * V ) / 0.9f, 0.0f, 1.0f ); // 中央付近は最大、四隅はゼロ。
			SetWeight( X, Y, static_cast<uint8>( 255.0f * T * T * ( 3.0f - 2.0f * T ) + 0.5f ) );
		}
	}
}

bool FSceneMeteringMask::SetFromImage( TArrayView<const FColor32> Pixels, int32 Width, int32 Height )
{
	const int64 Area = static_cast<int64>( Width ) * Height; // 1 区画の面積。幅と高さをそれぞれ Size 倍した整数座標で計算する。
	if ( Width <= 0 || Height <= 0 || Area != Pixels.Num() || !Pixels.GetData() )
	{
		return false;
	}
	for ( int32 Y = 0; Y < Size; ++Y )
	{
		const int64 Top = static_cast<int64>( Y ) * Height; // 区画の上端。
		const int64 Bottom = Top + Height; // 区画の下端。
		for ( int32 X = 0; X < Size; ++X )
		{
			const int64 Left = static_cast<int64>( X ) * Width; // 区画の左端。
			const int64 Right = Left + Width; // 区画の右端。
			int64 Sum = 0; // 境界の画素は重なる面積だけを加算する。
			for ( int64 Row = Top / Size; Row * Size < Bottom; ++Row )
			{
				const int64 H = NMath::Min( Bottom, ( Row + 1 ) * Size ) - NMath::Max( Top, Row * Size ); // 各行と重なる高さ。
				for ( int64 Col = Left / Size; Col * Size < Right; ++Col )
				{
					const int64 W = NMath::Min( Right, ( Col + 1 ) * Size ) - NMath::Max( Left, Col * Size ); // 各列と重なる幅。
					Sum += W * H * Pixels[static_cast<int32>( Row * Width + Col )].r;
				}
			}
			SetWeight( X, Y, static_cast<uint8>( ( Sum + Area / 2 ) / Area ) );
		}
	}
	return true;
}

bool FSceneMeteringMask::operator==( const FSceneMeteringMask& Other ) const
{
	for ( int32 Index = 0; Index < WordCount; ++Index )
	{
		if ( Packed[Index] != Other.Packed[Index] )
		{
			return false;
		}
	}
	return true;
}

bool FSceneMeteringMask::IsWhite() const
{
	for ( const uint32 Word : Packed )
	{
		if ( Word != 0xffffffffu )
		{
			return false;
		}
	}
	return true;
}
