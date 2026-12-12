// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

namespace NPlatformTime
{
	// タイムゾーンと夏時間を反映した現地の日時。経過時間の計測には使わない。
	struct FLocalClock
	{
		int32 Year = 0;          // 西暦。取得失敗時は 0。
		int32 Month = 0;         // 月（1 から 12）。
		int32 Day = 0;           // 日（1 から 31）。
		int32 Hour = 0;          // 時（0 から 23）。
		int32 Minute = 0;        // 分（0 から 59）。
		int32 Second = 0;        // 秒（うるう秒は 59）。
		int32 Millisecond = 0;   // 1 秒未満の端数（0 から 999）。
	};

	// 呼び出し時の現地の日時を返す。変換できなければすべて 0。
	FLocalClock GetLocalClock();
	// 後戻りしない時計のカウントを返す。起点は実装ごとに異なるので差だけを使う。
	int64 GetTicks();
	// 経過時間を求めるための 1 秒あたりのカウント数を返す。
	int64 GetTicksPerSecond();
	// 二つのカウントの差をミリ秒に直す。
	float64 TicksToMs( int64 Ticks );
	// 二つのカウントの差をマイクロ秒に直す。
	float64 TicksToUs( int64 Ticks );
	// 計測用のスレッド識別番号を返す。OS の番号とは限らない。実行権の判定には NThread::GetCurrentId を使う。
	uint32 GetCurrentThreadId();
}
