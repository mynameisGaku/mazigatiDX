// SPDX-License-Identifier: MIT
#include "LiveModuleBuild.h"

#include "Library/Core/Log/Log.h"
#include "Library/Core/Time/PlatformTime.h"
#include "Library/Framework/LiveCoding/LiveGameClass.h"
#include "Library/Framework/LiveCoding/LiveGameSource.h"
#include "Library/Core/Interfaces/Platform/IPlatformFileSystem.h"
#include "Library/Platform/System/FileSystem.h"
#include "Library/Platform/System/ProjectPaths.h"
#include "Library/Platform/System/LiveModule.h"

DEFINE_LOG_CATEGORY_STATIC( LogLiveCoding, Log )

namespace
{
	// モジュールではソースとヘッダーを監視し、エディターの一時ファイルを無視する。
	bool IsModuleSource( const FString& Path )
	{
		const FString Name = Path.ToLower(); // Windows の拡張子を小文字にそろえる。
		return Name.EndsWith( ".cpp" ) || Name.EndsWith( ".h" ) || Name.EndsWith( ".hpp" ) || Name.EndsWith( ".hxx" ) || Name.EndsWith( ".inl" );
	}

	// クラスの実装と補助ソースのどちらも、Source 配下の相対パスまで一致する場合だけ拾う。
	template<typename TEntry>
	bool ContainsSource( const TEntry* First, const FString& Suffix )
	{
		for ( const TEntry* Entry = First; Entry; Entry = Entry->Next )
		{
			const FString File = "/" + FString( Entry->SourceFile ).Replace( "\\", "/" ); // 登録マクロを置いた cpp。
			if ( File.EndsWith( Suffix, ESearchCase::IgnoreCase ) )
			{
				return true;
			}
		}
		return false;
	}

	// 登録済みの実装に加え、自動選択では本体ビルド後に増えた通常の実装の保存と削除も拾う。
	bool IsGameClassSource( const FString& Path )
	{
		if ( Path.StartsWith( "SelfTest/", ESearchCase::IgnoreCase ) || Path.StartsWith( "LiveCoding/", ESearchCase::IgnoreCase ) || !IsModuleSource( Path ) )
		{
			return false;
		}
		if ( !Path.EndsWith( ".cpp", ESearchCase::IgnoreCase ) )
		{
			return true;
		}
		const FString Suffix = "/Source/" + Path; // コンパイラーが絶対・相対どちらでファイル名を渡しても照合する。
		if ( ContainsSource( FLiveGameClass::Head(), Suffix ) || ContainsSource( FLiveGameSource::Head(), Suffix ) )
		{
			return true;
		}
		if ( !FLiveGameSource::ExcludedSources || Path.StartsWith( "Application/", ESearchCase::IgnoreCase ) || Path.Equals( "main.cpp", ESearchCase::IgnoreCase ) )
		{
			return false;
		}
		for ( const char* const* File = FLiveGameSource::ExcludedSources; *File; ++File )
		{
			if ( Path.Equals( *File, ESearchCase::IgnoreCase ) )
			{
				return false;
			}
		}
		// ソースだけの書きかけやプロジェクト外の単独ファイルでは世代を進めない。
		const FString Stem = FProjectPaths::GetBuildProjectRoot() / "Source" / Path.LeftChop( 4 ); // .cpp と同じ場所にある宣言。
		return NFileSystem::FileExists( Stem + ".h" ) || NFileSystem::FileExists( Stem + ".hpp" ) || NFileSystem::FileExists( Stem + ".hxx" );
	}
}

bool CLiveModuleBuild::Start( const FString& ProjectRoot, bool bWatch )
{
	const FString FrameworkRoot = FProjectPaths::GetBuildProjectRoot(); // ツールはホストをビルドした側にある。
	return Begin( ProjectRoot, FrameworkRoot, false, bWatch );
}

bool CLiveModuleBuild::StartGameClasses( const FString& ProjectRoot, const FString& FrameworkRoot, bool bWatch )
{
	return Begin( ProjectRoot, FrameworkRoot, true, bWatch );
}

bool CLiveModuleBuild::Begin( const FString& ProjectRoot, const FString& FrameworkRoot, bool bGameClasses, bool bWatch )
{
	if ( IsBuilding() || ProjectRoot.IsEmpty() || FrameworkRoot.IsEmpty() )
	{
		return false;
	}
	Shutdown();
	Root = NFileSystem::GetFullPath( ProjectRoot );
	Source = Root / ( bGameClasses ? "Source" : "Source/LiveCoding" );
	Script = NFileSystem::GetFullPath( FrameworkRoot / ( bGameClasses ? "Tools/LiveCoding/BuildGameClasses.ps1" : "Tools/BuildLiveModule.ps1" ) );
	if ( bGameClasses )
	{
		GameExecutable = NFileSystem::GetExecutableDirectory() / ( NFileSystem::GetExecutableName() + ".exe" );
	}
	if ( bWatch )
	{
		Watcher = NLiveModule::Create();
		if ( !Watcher || !Watcher->Watch( Source ) )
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
	BuildId = 0;
	bFailed = true;
	if ( !NFileSystem::FileExists( Script ) || !NFileSystem::DirectoryExists( Source ) )
	{
		LOG( LogLiveCoding, Warning, "Missing LiveCoding sources or build tools: %s, %s", *Root, *Script );
		return false;
	}
	BuildId = NPlatformTime::GetTicks();
	const IPlatformFileSystem& Files = NFileSystem::GetPlatformFileSystem(); // ログを開く前に、別の場所を指す作業フォルダーを除く。
	const FString Intermediate = FProjectPaths( Root ).GetIntermediateDirectory(); // ゲームごとに中間ファイルをまとめる。
	const FString Generations = Intermediate / ( GameExecutable.IsEmpty() ? "LiveCoding" : "LiveClasses" ); // 変更対象ごとの出力先。
	Directory = Generations / FString::Printf( "%lld", static_cast<long long>( BuildId ) );
	Process = NLiveModule::Create();
	if ( !Process || !Files.EnsureDirectory( Intermediate ) || !Files.IsDirectDirectory( Intermediate ) || !Files.EnsureDirectory( Generations ) || !Files.IsDirectDirectory( Generations ) || Files.DirectoryExists( Directory ) || !Files.EnsureDirectory( Directory ) || !Files.IsDirectDirectory( Directory ) || !Process->StartBuild( Script, Root, Directory, GameExecutable.IsEmpty() ? nullptr : &GameExecutable ) )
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
	if ( Watcher->PollChange( GameExecutable.IsEmpty() ? IsModuleSource : IsGameClassSource ) )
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
	if ( !bBuilt || !Result->Load( Directory / ( GameExecutable.IsEmpty() ? "ProjectModule.dll" : "GameClasses.dll" ) ) )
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
	BuildId = 0;
	bFailed = false;
	Directory.Empty();
	Script.Empty();
	Source.Empty();
	GameExecutable.Empty();
	Root.Empty();
}
