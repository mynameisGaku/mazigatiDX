// SPDX-License-Identifier: MIT
#include "LiveModule.h"
#include "Library/Platform/System/FileSystem.h"

#if defined( _WIN32 )
#include "Library/Platform/Windows/LiveCoding/WindowsLiveGameSession.h"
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

bool NLiveModule::IsIDECompileShortcutDown()
{
#if defined( _WIN32 )
	return CWindowsLiveModule::IsIDECompileShortcutDown();
#else
	return false;
#endif
}

TUniquePtr<ILiveGameSession> NLiveModule::OpenGameSession( const FString& Root, bool bGame, bool* bGameFound )
{
	if ( bGameFound )
	{
		*bGameFound = false;
	}
#if defined( _WIN32 )
	auto Session = MakeUnique<CWindowsLiveGameSession>(); // プロジェクトごとの一時的な連絡先。
	if ( !Root.IsEmpty() && Session->Open( NFileSystem::GetFullPath( Root ), bGame, bGameFound ) )
	{
		return MoveTemp( Session );
	}
#endif
	return nullptr;
}
