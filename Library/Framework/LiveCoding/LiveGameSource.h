// SPDX-License-Identifier: MIT
#pragma once

// ゲームクラスと一緒にビルドする補助ソースの記録。本体の起動時に一度だけつなぐ。
struct FLiveGameSource
{
	const char* SourceFile; // 登録を記述した cpp のパス。
	const FLiveGameSource* Next; // 先に登録された別のファイル。

	// このファイルを本体の保存監視に加える。ファイル名は文字列リテラルを使う。
	explicit FLiveGameSource( const char* File ) : SourceFile( File ), Next( Head() )
	{
		Head() = this;
	}

	// 静的初期化が終わった後は読み取り専用。未登録なら空。
	static const FLiveGameSource*& Head()
	{
		static const FLiveGameSource* First = nullptr; // 最後に登録したファイル。
		return First;
	}
};

// クラス以外の処理を分けた cpp の先頭に一度置く。DLL は本体の登録内容を使う。
#if defined( MAZIGATI_LIVE_CLASS_DLL )
#define REGISTER_LIVE_GAME_SOURCE()
#else
#define REGISTER_LIVE_GAME_SOURCE() static const FLiveGameSource GRegisteredLiveGameSource( __FILE__ );
#endif
