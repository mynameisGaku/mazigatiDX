// SPDX-License-Identifier: MIT
#include "SamplesApplication.h"

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Interfaces/Render/IRenderLookSettings.h"
#include "Library/Core/Log/Log.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Scene/SceneManager.h"
#include "Library/Platform/System/CommandLine.h"
#include "Library/Platform/System/FileSystem.h"
#include "Library/Platform/System/ProjectPaths.h"
#include "Source/Browser/BrowserScene.h"
#include "Source/Catalog/SampleCatalog.h"

DEFINE_LOG_CATEGORY_STATIC( LogSamples, Log )

FString CSamplesApplication::FindSampleRoot()
{
	const FString BuildRoot = FProjectPaths::GetBuildProjectRoot(); // ゲームと同じ出力先を使う開発ビルド。
	if ( !BuildRoot.IsEmpty() && NFileSystem::DirectoryExists( BuildRoot / "Samples/Assets" ) )
	{
		return BuildRoot / "Samples";
	}
	const FString Executable = NFileSystem::GetExecutableDirectory(); // 配布した実行ファイルの隣にある素材。
	if ( !Executable.IsEmpty() && NFileSystem::DirectoryExists( Executable / "Assets" ) )
	{
		return Executable;
	}
	// サンプルだけを独立したプロジェクトに複製して検査する場合。
	return !BuildRoot.IsEmpty() && NFileSystem::DirectoryExists( BuildRoot / "Assets" ) ? BuildRoot : FString();
}

void CSamplesApplication::OnInit()
{
	if ( auto* Assets = GetAppSubsystem<CAssetSubsystem>() )
	{
		const auto Override = NCommandLine::GetValue( "assets" ); // 個別に指定した素材の場所は最優先する。
		if ( Override && !Override->IsEmpty() )
		{
			Assets->SetRootDirectory( *Override );
		}
		else if ( const FString Root = FindSampleRoot(); !Root.IsEmpty() )
		{
			Assets->SetRootDirectory( Root / "Assets" );
		}
		LOG( LogSamples, Log, "Samples asset root: %s", *Assets->GetRootDirectory() );
	}

	// 撮影の比較では、サンプル全体の bloom を切れるようにする。
	if ( NCommandLine::HasFlag( "no-scene-bloom" ) )
	{
		if ( IRenderLookSettings* Look = GetAppSubsystem<IRenderLookSettings>() )
		{
			FSceneBloom Bloom = Look->GetSceneBloom();
			Bloom.bEnabled = false;
			Look->SetSceneBloom( Bloom );
		}
	}
	// デバッグ表示のウィンドウに、アセットの画面・エディタ・AI デバッガのボタンを並べる
	Overlay.OnDrawPanelItems = [this]() { NDebugUI::DrawAssetToolsButtons( AssetTools ); };
	Overlay.OnDrawWindows = [this]() { NDebugUI::DrawAssetTools( AssetTools ); };
	Overlay.Init();
	Overlay.SetDebugWindowVisible( false );
	Overlay.SetStatusLineVisible( false );

	CSampleCatalog& Catalog = CSampleCatalog::Get();
	for ( const FString& Reason : Catalog.GetRegistrationErrors() )
	{
		LOG( LogSamples, Error, "%s", *Reason );
	}

	CSceneManager& Scenes = GetSceneManager();
	Scenes.RegisterScene<CBrowserScene>( CSampleCatalog::GetBrowserSceneName() );
	Catalog.RegisterAll( Scenes );

	TArray<FString> Names;
	for ( const FSampleInfo& Sample : Catalog.GetSorted() )
	{
		Names.Add( Sample.Name );
	}
	LOG( LogSamples, Log, "Samples (%d): %s", Names.Num(), *FString::Join( Names, ", " ) );

	// --sample=Name で、そのサンプルから始める（無い名前なら、警告を出して一覧から始める）
	const TOptional<FString> Requested = NCommandLine::GetValue( "sample" );
	if ( Requested.IsSet() && Catalog.Find( Requested.GetValue() ) != nullptr )
	{
		Catalog.SetLastSelected( Requested.GetValue() );
		Scenes.ChangeScene( Requested.GetValue() );
	}
	else
	{
		if ( Requested.IsSet() )
		{
			LOG( LogSamples, Warning, "Unknown sample '%s'. Starting from the list.", *Requested.GetValue() );
		}
		Scenes.ChangeScene( CSampleCatalog::GetBrowserSceneName() );
	}
}

void CSamplesApplication::OnTick( float32 DeltaTime )
{
	Overlay.Tick();
}

void CSamplesApplication::OnDraw()
{
	Overlay.Draw( *this );
}

void CSamplesApplication::OnTerm()
{
	NDebugUI::ShutdownAssetTools( AssetTools );
	Overlay.Term();
}
