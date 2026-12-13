// SPDX-License-Identifier: MIT
#include "LiveModuleBuild.h"

#include "Library/Core/Log/Log.h"
#include "Library/Core/Time/PlatformTime.h"
#include "Library/Platform/System/FileSystem.h"
#include "Library/Platform/System/LiveModule.h"

DEFINE_LOG_CATEGORY_STATIC( LogLiveCoding, Log )

bool CLiveModuleBuild::Start( const FString& ProjectRoot, bool bWatch )
{
	if ( IsBuilding() || ProjectRoot.IsEmpty() )
	{
		return false;
	}
	Shutdown();
	Root = NFileSystem::GetFullPath( ProjectRoot );
	if ( bWatch )
	{
		Watcher = NLiveModule::Create();
		if ( !Watcher || !Watcher->Watch( Root / "LiveCoding" ) )
		{
			LOG( LogLiveCoding, Warning, "Cannot watch LiveCoding (%u), use manual compilation", Watcher ? Watcher->GetLastErrorCode() : 0u );
			Watcher.Reset();
		}
	}
	return Launch();
}

bool CLiveModuleBuild::Launch()
{
	LastChange = 0;
	Directory.Empty();
	bFailed = true;
	// プロジェクト側の任意のスクリプトを拾わず、本体をビルドしたツリーを使う。
	const FString Executable = NFileSystem::GetExecutableDirectory(); // x64/構成/ が基準。
	const FString Script = NFileSystem::GetFullPath( Executable / "../../Tools/BuildLiveModule.ps1" ); // 本体と共通のツール。
	if ( Executable.IsEmpty() || !NFileSystem::FileExists( Script ) || !NFileSystem::DirectoryExists( Root / "LiveCoding" ) )
	{
		LOG( LogLiveCoding, Warning, "Missing LiveCoding sources or build tools: %s, %s", *Root, *Script );
		return false;
	}
	Directory = Root / "Saved/LiveCoding" / FString::Printf( "%lld", static_cast<long long>( NPlatformTime::GetTicks() ) );
	Process = NLiveModule::Create();
	if ( !Process || NFileSystem::DirectoryExists( Directory ) || !NFileSystem::EnsureDirectory( Directory ) || !Process->StartBuild( Script, Root, Directory ) )
	{
		LOG( LogLiveCoding, Warning, "Could not start C++ build (%u): %s", Process ? Process->GetLastErrorCode() : 0u, *Directory );
		Process.Reset();
		return false;
	}
	bFailed = false;
	return true;
}

void CLiveModuleBuild::PollChanges()
{
	if ( !Watcher )
	{
		return;
	}
	if ( Watcher->PollChange() )
	{
		LastChange = NPlatformTime::GetTicks();
	}
	if ( Watcher->GetLastErrorCode() != 0 )
	{
		LOG( LogLiveCoding, Warning, "LiveCoding watch stopped (%u), use manual compilation", Watcher->GetLastErrorCode() );
		Watcher.Reset();
	}
	constexpr float64 DelayMs = 350.0; // 保存中の一時ファイルと置き換えを一回のビルドにまとめる。
	if ( LastChange && !IsBuilding() && NPlatformTime::TicksToMs( NPlatformTime::GetTicks() - LastChange ) >= DelayMs )
	{
		Launch();
	}
}

bool CLiveModuleBuild::Poll( TUniquePtr<ILiveModule>& Result )
{
	PollChanges();
	bool bBuilt = false; // 終了コードが成功のときだけ DLL を開く。
	if ( !Process || !Process->PollBuild( bBuilt ) )
	{
		return false;
	}
	Result = MoveTemp( Process );
	if ( !bBuilt || !Result->Load( Directory / "ProjectModule.dll" ) )
	{
		LOG( LogLiveCoding, Warning, "Build or DLL load failed (%u): %s", Result->GetLastErrorCode(), *GetLogPath() );
		Result.Reset();
	}
	return true;
}

void CLiveModuleBuild::Report( bool bSuccess, int32 Generation )
{
	bFailed = !bSuccess;
	LOG( LogLiveCoding, Log, "C++ %s, active generation #%d: %s", bSuccess ? "loaded" : "rejected", Generation, *GetLogPath() );
}

FString CLiveModuleBuild::GetLogPath() const
{
	return Directory.IsEmpty() ? FString() : Directory / "Build.log";
}

void CLiveModuleBuild::Shutdown()
{
	Process.Reset();
	Watcher.Reset();
	LastChange = 0;
	bFailed = false;
	Directory.Empty();
	Root.Empty();
}
