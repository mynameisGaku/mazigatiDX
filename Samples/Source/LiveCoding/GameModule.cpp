// SPDX-License-Identifier: MIT
#include "Library/Framework/LiveCoding/LiveModuleAPI.h"
#include "GameModuleFrame.h"

// ゲームの軌道を更新する関数表。エディターの選択物には触れない。
using FGameModuleAPI = TLiveModuleAPI<FGameModuleFrame>;

namespace
{
	constexpr float PlanetSpeed = 90.0f; // 負にすると惑星が逆向きに回る（度毎秒）。
	constexpr float MoonSpeed = 180.0f; // 月の軌道に足す回転速度（度毎秒）。

	// 最初の起動時だけ経過時間をゼロにする。同じ版の再ビルドでは時間を引き継ぐ。
	bool Prepare( double* State, bool bRestored ) noexcept
	{
		if ( !bRestored )
		{
			State[0] = 0.0;
		}
		return true;
	}

	// ゲームが物体を動かす前に、今の経過時間と親子それぞれの回転速度を渡す。
	void Update( double* State, FGameModuleFrame* Frame ) noexcept
	{
		State[0] += Frame->DeltaSeconds;
		Frame->ElapsedSeconds = State[0];
		Frame->PlanetSpeed = PlanetSpeed;
		Frame->MoonSpeed = MoonSpeed;
	}
}

// ゲーム専用の関数表を返す。この表の参照は同じ DLL を使う間だけ有効。
extern "C" __declspec( dllexport ) const FGameModuleAPI* GetLiveGameModuleAPI() noexcept
{
	static const FGameModuleAPI API{ FGameModuleAPI::Version, sizeof( FGameModuleAPI ), 1, Prepare, Update, nullptr }; // 状態の第 1 版は経過秒数を先頭に持つ。
	return &API;
}
