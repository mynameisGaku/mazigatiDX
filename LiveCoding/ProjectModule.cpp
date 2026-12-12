// SPDX-License-Identifier: MIT
#include "Library/Framework/LiveCoding/LiveModuleAPI.h"
#include <cstdio>

namespace
{
	constexpr float Step = 0.25f; // 実行ごとに選択物を持ち上げる距離（メートル）。

	// 初回だけ回数をゼロにする。再コンパイル時は前の回数を受け取る。
	bool Prepare( double* State, bool bRestored ) noexcept
	{
		if ( !bRestored )
		{
			State[0] = 0;
		}
		return true;
	}

	// 実行操作があったときだけ選択物の高さを変え、状態をメニューに返す。
	void Update( double* State, FLiveModuleFrame* Frame ) noexcept
	{
		if ( Frame->bRun && Frame->SelectedId >= 0 )
		{
			Frame->Position[1] += Step;
			Frame->bApplyPosition = true;
			State[0] += 1;
		}
		std::snprintf( Frame->Status, sizeof( Frame->Status ), "Y +%.2f m    x %.0f", Step, State[0] );
	}
}

// ホストはこの関数から規約とコールバックを受け取る。
extern "C" __declspec( dllexport ) const FLiveModuleAPI* GetLiveModuleAPI() noexcept
{
	static const FLiveModuleAPI API{ FLiveModuleAPI::Version, sizeof( FLiveModuleAPI ), 1, Prepare, Update, nullptr }; // この DLL に属する関数だけを登録する。
	return &API;
}
