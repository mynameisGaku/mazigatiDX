// SPDX-License-Identifier: MIT
#include "FileSystem.h"
#include "FileSystemLog.h"
#include "Library/Core/Interfaces/Platform/IPlatformFileSystem.h"
#include "Library/Core/Log/Log.h"

DEFINE_LOG_CATEGORY( LogFileSystem )

namespace
{
	// ドライブ指定、共有パス、ルートからのパスは他の場所を探さない。
	bool IsAbsolutePath( const FString& Path )
	{
		// "C:..." / "\\server\..." / "/..."
		return ( Path.Len() >= 2 && Path[1] == ':' ) || Path.StartsWith( "\\" ) || Path.StartsWith( "/" );
	}

	// 最後の区切りより前（区切りが無ければ空）
	FString GetParentDirectory( const FString& Directory )
	{
		const int32 Backslash = Directory.FindLast( "\\" ); // 最後の逆斜線。
		const int32 Slash = Directory.FindLast( "/" ); // 最後の斜線。
		const int32 Index = Backslash > Slash ? Backslash : Slash; // より末尾に近い区切り。
		if ( Index == 0 && Directory.Len() > 1 && Directory[0] == '/' )
		{
			return "/"; // 一つ上がルートならそこも検索する。ルート自身には親がない。
		}
		return Index > 0 ? Directory.Left( Index ) : FString();
	}

	// 作業ディレクトリ -> exe のフォルダ -> その親 の順に Exists( パス ) を試して、最初に見つかったものを返す
	template<typename Predicate>
	TOptional<FString> FindFromBaseDirectories( const IFileLookup& Files, const char* Kind, const FString& RelativePath, int32 MaxParentLevels, Predicate Exists )
	{
		// 見つからないのが普通のこともある（省略可能な設定ファイルなど）ので、結果は Verbose。呼び出し側が重大度を決める
		if ( IsAbsolutePath( RelativePath ) )
		{
			if ( Exists( RelativePath ) )
			{
				return RelativePath;
			}
			LOG( LogFileSystem, Verbose, "%s not found: %s", Kind, *RelativePath );
			return NullOpt;
		}

		// 作業ディレクトリ
		if ( Exists( RelativePath ) )
		{
			LOG( LogFileSystem, Verbose, "Found %s %s (working directory)", Kind, *RelativePath );
			return RelativePath;
		}

		// exe のフォルダとその親
		FString Directory = GetParentDirectory( Files.GetExecutablePath() ); // 探索する階層。
		for ( int32 Level = 0; Level <= MaxParentLevels && !Directory.IsEmpty(); ++Level )
		{
			const FString Candidate = Directory / RelativePath; // この階層で調べる候補。
			if ( Exists( Candidate ) )
			{
				LOG( LogFileSystem, Verbose, "Found %s %s", Kind, *Candidate );
				return Candidate;
			}
			Directory = GetParentDirectory( Directory );
		}
		LOG( LogFileSystem, Verbose, "%s not found: %s (searched the working directory and up to %d level(s) above the executable)", Kind, *RelativePath, MaxParentLevels );
		return NullOpt;
	}

	// 一階層ずつ列挙し、対象の拡張子に一致するファイルだけを相対パスで記録する。
	void ListRecursiveInto( const IPlatformFileSystem& Files, const FString& Root, const FString& Relative, const TArray<FString>& Extensions, TArray<FString>& Out, int32 Depth )
	{
		if ( Depth > 16 )
		{
			return; // リンク先が親に戻る場合も探索を打ち切る。
		}
		const FString Directory = Relative.IsEmpty() ? Root : Root / Relative; // 現在列挙するフォルダ。
		const auto Visit = [&]( const FString& Name, bool bDirectory ) // 一つの項目を処理してから次に進む。
		{
			if ( Name == "." || Name == ".." )
			{
				return;
			}
			const FString Child = Relative.IsEmpty() ? Name : Relative + "/" + Name; // 元の場所からの相対パス。
			if ( bDirectory )
			{
				ListRecursiveInto( Files, Root, Child, Extensions, Out, Depth + 1 );
				return;
			}
			bool bMatch = Extensions.IsEmpty(); // 指定が空ならすべてのファイルが対象。
			for ( const FString& Extension : Extensions )
			{
				if ( Name.EndsWith( Extension, ESearchCase::IgnoreCase ) )
				{
					bMatch = true;
					break;
				}
			}
			if ( bMatch )
			{
				Out.Add( Child );
			}
		};
		Files.VisitDirectory( Directory, "*", Visit );
	}
}

bool NFileSystem::FileExists( const FString& Path )
{
	return GetPlatformFileSystem().FileExists( Path );
}

bool NFileSystem::DirectoryExists( const FString& Path )
{
	return GetPlatformFileSystem().DirectoryExists( Path );
}

FString NFileSystem::GetExecutableDirectory()
{
	return GetParentDirectory( GetPlatformFileSystem().GetExecutablePath() );
}

FString NFileSystem::GetExecutableName()
{
	const FString FullPath = GetPlatformFileSystem().GetExecutablePath(); // OS から取得した実行ファイルの場所。
	if ( FullPath.IsEmpty() )
	{
		return "game";
	}
	const int32 Backslash = FullPath.FindLast( "\\" ); // 最後の逆斜線。
	const int32 Slash = FullPath.FindLast( "/" ); // 最後の斜線。
	const int32 SeparatorIndex = Backslash > Slash ? Backslash : Slash; // ファイル名の直前の区切り。
	const FString FileName = SeparatorIndex == INDEX_NONE ? FullPath : FullPath.RightChop( SeparatorIndex + 1 ); // 拡張子を含む名前。

	const int32 DotIndex = FileName.FindLast( "." ); // 拡張子の先頭。
	return DotIndex > 0 ? FileName.Left( DotIndex ) : FileName;
}

FString NFileSystem::GetWorkingDirectory()
{
	return GetPlatformFileSystem().GetWorkingDirectory();
}

FString NFileSystem::GetFullPath( const FString& Path )
{
	return GetPlatformFileSystem().GetFullPath( Path );
}

TOptional<FString> NFileSystem::FindFile( const FString& RelativePath, int32 MaxParentLevels )
{
	return FindFile( GetPlatformFileSystem(), RelativePath, MaxParentLevels );
}

TOptional<FString> NFileSystem::FindDirectory( const FString& RelativePath, int32 MaxParentLevels )
{
	return FindDirectory( GetPlatformFileSystem(), RelativePath, MaxParentLevels );
}

FString NFileSystem::FindProjectRoot()
{
	return FindProjectRoot( GetPlatformFileSystem() );
}

TOptional<FString> NFileSystem::FindFile( const IFileLookup& Files, const FString& RelativePath, int32 MaxParentLevels )
{
	return FindFromBaseDirectories( Files, "file", RelativePath, MaxParentLevels, [&Files]( const FString& Path ) { return Files.FileExists( Path ); } );
}

TOptional<FString> NFileSystem::FindDirectory( const IFileLookup& Files, const FString& RelativePath, int32 MaxParentLevels )
{
	return FindFromBaseDirectories( Files, "directory", RelativePath, MaxParentLevels, [&Files]( const FString& Path ) { return Files.DirectoryExists( Path ); } );
}

FString NFileSystem::FindProjectRoot( const IFileLookup& Files )
{
	const TOptional<FString> ConfigDirectory = FindDirectory( Files, "Config" ); // 設定が置かれた場所。
	if ( !ConfigDirectory.IsSet() )
	{
		const FString Working = Files.GetWorkingDirectory(); // 設定がなければ作業場所を使う。
		LOG( LogFileSystem, Warning, "Config folder not found. Using the working directory as the project root: %s", *Working );
		return Working;
	}
	const FString FullPath = Files.GetFullPath( ConfigDirectory.GetValue() ); // 作業場所に対する絶対パス。
	const FString Parent = GetParentDirectory( FullPath ); // Config を置いているフォルダ。
	return Parent.IsEmpty() ? Files.GetWorkingDirectory() : Parent;
}

bool NFileSystem::EnsureDirectory( const FString& Path )
{
	return GetPlatformFileSystem().EnsureDirectory( Path );
}

TArray<FString> NFileSystem::ListFiles( const FString& Directory, const FString& Pattern )
{
	TArray<FString> Result; // 直下のファイルの名前だけを記録する。
	const auto Visit = [&Result]( const FString& Name, bool bDirectory ) // ディレクトリは結果から除く。
	{
		if ( !bDirectory )
		{
			Result.Add( Name );
		}
	};
	GetPlatformFileSystem().VisitDirectory( Directory, Pattern, Visit );
	return Result;
}

TArray<FString> NFileSystem::ListFilesRecursive( const FString& Directory, const TArray<FString>& Extensions )
{
	TArray<FString> Result; // OS の列挙順に左右されないよう最後に並べ替える。
	ListRecursiveInto( GetPlatformFileSystem(), Directory, FString(), Extensions, Result, 0 );
	Result.Sort( []( const FString& A, const FString& B ) { return A.Compare( B, ESearchCase::IgnoreCase ) < 0; } );
	return Result;
}

int64 NFileSystem::GetFileSize( const FString& Path )
{
	return GetPlatformFileSystem().GetFileSize( Path );
}

bool NFileSystem::GetLastWriteTime( const FString& Path, FFileTime& OutTime )
{
	return GetPlatformFileSystem().GetLastWriteTime( Path, OutTime );
}

FFileTime NFileSystem::GetCurrentLocalTime()
{
	return GetPlatformFileSystem().GetCurrentLocalTime();
}

bool NFileSystem::RenameFile( const FString& From, const FString& To )
{
	return GetPlatformFileSystem().RenameFile( From, To );
}

bool NFileSystem::OverwriteFile( const FString& From, const FString& To )
{
	return GetPlatformFileSystem().OverwriteFile( From, To );
}

bool NFileSystem::RemoveFile( const FString& Path )
{
	return GetPlatformFileSystem().RemoveFile( Path );
}
