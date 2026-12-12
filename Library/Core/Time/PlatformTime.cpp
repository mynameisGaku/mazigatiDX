// SPDX-License-Identifier: MIT
#include "PlatformTime.h"

// Windows でも移植用の時計を単独で検査できる。実行中に時計の単位を変更しない。
#if defined( _WIN32 ) && !( defined( MAZIGATI_USE_PORTABLE_TIME ) && MAZIGATI_USE_PORTABLE_TIME )
#include "Private/WindowsPlatformTime.inl"
#else
#include "Private/PortablePlatformTime.inl"
#endif

float64 NPlatformTime::TicksToMs( int64 Ticks )
{
	return static_cast<float64>( Ticks ) * 1000.0 / static_cast<float64>( GetTicksPerSecond() );
}

float64 NPlatformTime::TicksToUs( int64 Ticks )
{
	return static_cast<float64>( Ticks ) * 1000000.0 / static_cast<float64>( GetTicksPerSecond() );
}
