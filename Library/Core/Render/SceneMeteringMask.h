// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

struct FColor32;
template<typename T>
class TArrayView;

// 画面を上から行単位で並べた測光の重み。白は全量、黒は測光から除く。
struct FSceneMeteringMask
{
	static constexpr int32 Size = 12; // 画面の縦と横それぞれの分割数。
	static constexpr int32 WordCount = Size * Size / 4; // 描画命令とシェーダーで共通の 32 ビット数。
	uint32 Packed[WordCount] = {}; // 一つの整数に左から 4 点を下位バイト順に格納する。

	// 指定しなければ画面全体を均等に測る。
	constexpr FSceneMeteringMask()
	{
		for ( uint32& Word : Packed )
		{
			Word = 0xffffffffu;
		}
	}

	// 範囲外の点は黒として返す。
	uint8 GetWeight( int32 X, int32 Y ) const;
	// 1 点の重みを設定する。範囲外なら変更しない。
	void SetWeight( int32 X, int32 Y, uint8 Weight );
	// 全点を指定した重みにする。
	void SetUniform( uint8 Weight );
	// 中央から外周に向かって滑らかに重みを下げる。
	void SetCenterWeighted();
	// 画像の赤成分を面積で平均する。寸法や画素数が不正なら変更せず false を返す。
	bool SetFromImage( TArrayView<const FColor32> Pixels, int32 Width, int32 Height );
	// 全点が白なら、描画命令への追加や重みの計算を省ける。
	bool IsWhite() const;
	// 編集前後の全点が同じ値かを返す。
	bool operator==( const FSceneMeteringMask& Other ) const;
	// 異なる点が一つでもあれば真。
	bool operator!=( const FSceneMeteringMask& Other ) const { return !( *this == Other ); }
};

static_assert( sizeof( FSceneMeteringMask ) == FSceneMeteringMask::WordCount * sizeof( uint32 ) );
