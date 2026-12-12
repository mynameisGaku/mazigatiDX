// SPDX-License-Identifier: MIT
#include "BackendInfo.h"

EPlatformBackend NBackendInfo::Get()
{
	return NBackendSelection::GetRequested();
}

FString NBackendInfo::GetName()
{
	return GetName( Get() );
}

FString NBackendInfo::GetName( EPlatformBackend Backend )
{
	return NBackendSelection::GetName( Backend );
}

TArray<EPlatformBackend> NBackendInfo::GetAvailable()
{
	return NBackendSelection::GetAvailable();
}

bool NBackendInfo::TryParse( const FString& Name, EPlatformBackend& Out )
{
	return NBackendSelection::TryParse( Name, Out );
}
