// SPDX-License-Identifier: MIT
#include "Library/Core/Log/Log.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/Asset/Loading/AssetPathResolver.h"
#include "Library/Framework/Engine/GameMain.h"
#include "Library/Framework/World/Definition/WorldDefinition.h"
#include "Library/Framework/World/Runtime/WorldExport.h"
#include "Library/Platform/System/CommandLine.h"
#include "Source/Application/GameApplication.h"
#include "Source/Scene/GameScene.h"

DEFINE_LOG_CATEGORY_STATIC( LogWorldGeneration, Log )

// 生成だけを依頼された場合は、ゲームのウィンドウや物理シーンを作らずに配置を確定する。
int main()
{
	if ( NCommandLine::HasFlag( "build-initial-world" ) )
	{
		// リンク後はビルド用の配置だけを更新する。ログ、画面設定、Saved に触れない。
		NGameThread::Bind();
		FWorldDefinition Initial; // 実行ファイルと同じ構成のゲーム定義。
		FString Error; // 初期配置を組めない場合はビルドに失敗を返す。
		return CGameScene::BuildWorld( Initial, Error ) && NWorld::PublishInitialWorld( Initial ) ? 0 : 1;
	}
	const auto Generate = NCommandLine::GetValue( "generate-world" ); // 出力先は Assets からの相対名。
	if ( Generate || NCommandLine::HasFlag( "generate-world" ) )
	{
		return NGameMain::Run( {}, [&]( const FWindowSettings& )
		{
			if ( !Generate || NCommandLine::GetValue( "export-world" ) || NCommandLine::GetValue( "export-frame" ) || NCommandLine::GetValue( "play-world" ) || NCommandLine::GetValue( "play-session" ) )
			{
				LOG( LogWorldGeneration, Error, "Specify --generate-world=Worlds/Initial.gxworld without playback or frame capture." );
				return 1;
			}
			FWorldDefinition World; // 通常のゲーム開始と同じ配置の定義。
			FString Error; // C++ 定義の問題と保存先の問題を同じログに残す。
			if ( !CGameScene::BuildWorld( World, Error ) || !NWorld::ExportWorld( CAssetPathResolver().GetRootDirectory(), *Generate, World, Error ) )
			{
				LOG( LogWorldGeneration, Error, "World generation failed: %s", *Error );
				return 1;
			}
			LOG( LogWorldGeneration, Log, "Generated %s (%d objects)", **Generate, World.Objects.Num() );
			return 0;
		} );
	}
	return NGameMain::RunGame<CGameApplication>();
}
