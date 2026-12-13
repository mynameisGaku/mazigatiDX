// SPDX-License-Identifier: MIT
#include "LiveModule.h"

#if defined( _WIN32 )
#include "Library/Platform/Windows/LiveCoding/WindowsLiveModule.h"
#endif

TUniquePtr<ILiveModule> NLiveModule::Create()
{
#if defined( _WIN32 )
	return MakeUnique<CWindowsLiveModule>();
#else
	return nullptr;
#endif
}
