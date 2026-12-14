// SPDX-License-Identifier: MIT
#include "ProjectPaths.h"

#include "Library/Core/Interfaces/Platform/IPlatformFileSystem.h"
#include "Library/Core/Time/PlatformTime.h"
#include "Library/Platform/System/FileSystem.h"

FProjectPaths::FProjectPaths()
	: ProjectRoot( NFileSystem::FindProjectRoot() )
{
}

FProjectPaths::FProjectPaths( const FString& InProjectRoot )
	: ProjectRoot( InProjectRoot )
{
}

FString FProjectPaths::GetConfigDirectory() const
{
	return ProjectRoot / "Config";
}

FString FProjectPaths::GetIntermediateDirectory() const
{
	return ProjectRoot / "Intermediate";
}

FString FProjectPaths::GetBuildProjectRoot()
{
	const FString Directory = NFileSystem::GetExecutableDirectory().Replace( "\\", "/" ); // 構成ごとの実行場所。
	const int32 Start = Directory.FindLast( "/Intermediate/Binaries/", ESearchCase::IgnoreCase ); // 検査用コピーでは一番内側のビルドを選ぶ。
	return Start > 0 ? Directory.Left( Start ) : FString();
}

FString FProjectPaths::CreatePendingFile( const FString& Destination, const FString& Text )
{
	const FString Path = NFileSystem::GetFullPath( Destination ).Replace( "\\", "/" ); // 置換先を絶対パスに揃える。
	const int32 LastSlash = Path.FindLast( "/" ); // ファイル名を取り除く位置。
	if ( Destination.IsEmpty() || LastSlash <= 0 )
	{
		return FString();
	}
	const IPlatformFileSystem& Files = NFileSystem::GetPlatformFileSystem(); // 同名ファイルを上書きせずに作成する。
	const FString Directory = Path.Left( LastSlash ); // 保存場所を指定した場合は同じドライブ内で置換する。
	FString Root = Directory; // 配布先の親が書き込み禁止なら保存先の下を使う。
	if ( Files.IsDirectDirectory( Directory ) )
	{
		if ( Directory.EndsWith( "/Config", ESearchCase::IgnoreCase ) )
		{
			Root = Directory.Left( Directory.FindLast( "/" ) );
		}
		else if ( Directory.EndsWith( "/Saved/SaveGames", ESearchCase::IgnoreCase ) || Directory.EndsWith( "/Saved/Editor", ESearchCase::IgnoreCase ) )
		{
			const FString Saved = Directory.Left( Directory.FindLast( "/" ) ); // 別ドライブを指すリンクなら置換先の下を使う。
			if ( Files.IsDirectDirectory( Saved ) )
			{
				Root = Saved.Left( Saved.FindLast( "/" ) );
			}
		}
	}

	for ( int32 Location = 0; Location < 2; ++Location )
	{
		const FString Candidate = FProjectPaths( Location == 0 ? Root : Directory ).CreateIntermediateFile( Text ); // 先にプロジェクト内で試す。
		if ( !Candidate.IsEmpty() )
		{
			return Candidate;
		}
		if ( Root == Directory )
		{
			break;
		}
	}
	return FString();
}

FString FProjectPaths::GetSavedDirectory() const
{
	return ProjectRoot / "Saved";
}

FString FProjectPaths::GetLogsDirectory() const
{
	return GetSavedDirectory() / "Logs";
}

FString FProjectPaths::GetScreenshotsDirectory() const
{
	return GetSavedDirectory() / "Screenshots";
}

FString FProjectPaths::GetSaveGamesDirectory() const
{
	return GetSavedDirectory() / "SaveGames";
}

FString FProjectPaths::GetCrashesDirectory() const
{
	return GetSavedDirectory() / "Crashes";
}

FString FProjectPaths::GetProfilerDirectory() const
{
	return GetSavedDirectory() / "Profiler";
}

FString FProjectPaths::GetConsoleHistoryFile() const
{
	return GetSavedDirectory() / "ConsoleHistory.txt";
}

FString FProjectPaths::CreateIntermediateFile( const FString& Text ) const
{
	const auto& Files = NFileSystem::GetPlatformFileSystem(); // 完成後の移動までは排他的に確保する。
	const FString Intermediate = GetIntermediateDirectory(); // 置換までの一時保存先。
	const FString Pending = Intermediate / "Pending"; // ビルド出力と分けておく。
	if ( Files.EnsureDirectory( Intermediate ) && Files.IsDirectDirectory( Intermediate ) && Files.EnsureDirectory( Pending ) && Files.IsDirectDirectory( Pending ) )
	{
		for ( int32 Attempt = 0; Attempt < 4; ++Attempt )
		{
			const FString Candidate = Pending / FString::Printf( "%lld_%d.tmp", static_cast<long long>( NPlatformTime::GetTicks() ), Attempt ); // 同時書き込み時も新規作成のみ許可する。
			if ( Files.WriteNewText( Candidate, Text ) )
			{
				return Candidate;
			}
		}
	}
	return FString();
}
