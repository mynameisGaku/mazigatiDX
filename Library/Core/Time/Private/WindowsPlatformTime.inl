// SPDX-License-Identifier: MIT
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

namespace
{
	// 高精度カウンターが 1 秒に刻む回数を取得する。
	int64 QueryFrequency()
	{
		LARGE_INTEGER Frequency; // Windows が返す起動中一定の周波数。
		::QueryPerformanceFrequency( &Frequency );
		return Frequency.QuadPart;
	}
}

int64 NPlatformTime::GetTicks()
{
	LARGE_INTEGER Counter; // 壁時計の修正に影響されない経過カウント。
	::QueryPerformanceCounter( &Counter );
	return Counter.QuadPart;
}

int64 NPlatformTime::GetTicksPerSecond()
{
	static const int64 Frequency = QueryFrequency(); // 初回だけ問い合わせ、他の翻訳単位の初期化順序に依存させない。
	return Frequency;
}

NPlatformTime::FLocalClock NPlatformTime::GetLocalClock()
{
	SYSTEMTIME Now; // 現地の日時を一度に取得する。
	::GetLocalTime( &Now );
	FLocalClock Clock; // OS 固有の型を公開せず各項目を渡す。
	Clock.Year = Now.wYear;
	Clock.Month = Now.wMonth;
	Clock.Day = Now.wDay;
	Clock.Hour = Now.wHour;
	Clock.Minute = Now.wMinute;
	Clock.Second = Now.wSecond < 60 ? Now.wSecond : 59;
	Clock.Millisecond = Now.wMilliseconds;
	return Clock;
}

uint32 NPlatformTime::GetCurrentThreadId()
{
	return static_cast<uint32>( ::GetCurrentThreadId() );
}
