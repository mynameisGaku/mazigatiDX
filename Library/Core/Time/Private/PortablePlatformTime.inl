// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Thread/Atomic.h"
#include <chrono>
#include <ctime>

namespace
{
	// 計測で最初に使うときにスレッド番号を割り当てる。周回時も未登録を表す 0 は使わない。
	uint32 AllocateProfilerThreadId()
	{
		static TAtomic<uint32> Next{ 1 }; // 初回の問い合わせだけで共有する通し番号。
		uint32 Id; // このスレッドに返す番号。
		do
		{
			Id = Next.FetchAdd( 1u, EMemoryOrder::Relaxed );
		}
		while ( Id == 0 );
		return Id;
	}
}

int64 NPlatformTime::GetTicks()
{
	// システム時刻の補正で待ち時間やプロファイラーの区間が逆転しないようにする。
	const auto Elapsed = std::chrono::steady_clock::now().time_since_epoch(); // 単調時計の起点からの時間。
	return std::chrono::duration_cast<std::chrono::nanoseconds>( Elapsed ).count();
}

int64 NPlatformTime::GetTicksPerSecond()
{
	return 1000000000; // 実際の時計の分解能にかかわらず、カウントはナノ秒に統一する。
}

NPlatformTime::FLocalClock NPlatformTime::GetLocalClock()
{
	const auto Now = std::chrono::system_clock::now(); // 秒の境界でずれないよう、日時と端数をこの一回から得る。
	const auto Seconds = std::chrono::floor<std::chrono::seconds>( Now ); // 時刻の変換前に端数を切り捨てる。
	const std::time_t Timestamp = std::chrono::system_clock::to_time_t( Seconds ); // 現地の日時へ変換する秒数。
	std::tm Local{}; // ほかのスレッドと共有しない変換先。
#if defined( _WIN32 )
	const bool bConverted = ::localtime_s( &Local, &Timestamp ) == 0; // Windows の変換は成功時に 0 を返す。
#else
	const bool bConverted = ::localtime_r( &Timestamp, &Local ) != nullptr; // POSIX の変換は成功時に変換先を返す。
#endif
	if ( !bConverted )
	{
		return {};
	}

	FLocalClock Clock; // 年・月を暦の表記にそろえて返す。
	Clock.Year = Local.tm_year + 1900;
	Clock.Month = Local.tm_mon + 1;
	Clock.Day = Local.tm_mday;
	Clock.Hour = Local.tm_hour;
	Clock.Minute = Local.tm_min;
	Clock.Second = Local.tm_sec < 60 ? Local.tm_sec : 59;
	Clock.Millisecond = static_cast<int32>( std::chrono::duration_cast<std::chrono::milliseconds>( Now - Seconds ).count() );
	return Clock;
}

uint32 NPlatformTime::GetCurrentThreadId()
{
	static thread_local const uint32 Id = AllocateProfilerThreadId(); // 計測中にスレッドを追跡する番号。OS への操作には使わない。
	return Id;
}
