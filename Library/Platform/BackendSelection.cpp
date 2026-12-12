// SPDX-License-Identifier: MIT
#include "BackendSelection.h"
#include "Library/Core/Collection/Optional.h"
#include "Library/Platform/System/CommandLine.h"

EPlatformBackend NBackendSelection::GetRequested()
{
#if MAZIGATI_BACKEND == MAZIGATI_BACKEND_DXLIB
	return EPlatformBackend::DxLib;
#elif MAZIGATI_BACKEND == MAZIGATI_BACKEND_DX12
	return EPlatformBackend::DX12;
#elif MAZIGATI_BACKEND == MAZIGATI_BACKEND_NULL
	return EPlatformBackend::Null;
#else
	return GetRequested( NCommandLine::Get() );
#endif
}

EPlatformBackend NBackendSelection::GetRequested( const FString& CommandLine )
{
	const TOptional<FString> Value = NCommandLine::GetValue( CommandLine, "backend" ); // 選択値。
	if ( Value.IsSet() )
	{
		if ( Value.GetValue().Equals( "null", ESearchCase::IgnoreCase ) )
		{
			return EPlatformBackend::Null;
		}
		if ( Value.GetValue().Equals( "dx12", ESearchCase::IgnoreCase ) )
		{
			return EPlatformBackend::DX12;
		}
	}
	return EPlatformBackend::DxLib;
}

FPlatformServiceSelection NBackendSelection::GetServices()
{
	return GetServices( GetRequested() );
}

FPlatformServiceSelection NBackendSelection::GetServices( EPlatformBackend Backend )
{
	using EProvider = EPlatformServiceProvider;
	// 音声、入力、ウィンドウ操作、動画の順に、同時に使用できる組み合わせを指定する。
	switch ( Backend )
	{
	case EPlatformBackend::DxLib:
		return { EProvider::DxLib, EProvider::DxLib, EProvider::DxLib, EProvider::DxLib };
	case EPlatformBackend::DX12:
		return { EProvider::Windows, EProvider::Windows, EProvider::Windows, EProvider::Windows };
	case EPlatformBackend::Null:
		return { EProvider::Null, EProvider::Null, EProvider::Null, EProvider::Null };
	default:
		return {};
	}
}

bool NBackendSelection::IsNullRequested()
{
	return GetRequested() == EPlatformBackend::Null;
}

bool NBackendSelection::IsNullRequested( const FString& CommandLine )
{
	return GetRequested( CommandLine ) == EPlatformBackend::Null;
}
