#include "Library/Framework/Engine/GameMain.h"
#include "Source/Application/EditorApplication.h"
#include "Library/Platform/System/CommandLine.h"
#include "Library/Platform/System/FileSystem.h"

// エディタ専用の実行ファイルの入口。ウィンドウの設定は Config/ScreenConfig.json から読み込まれる（無ければ既定値）
int main()
{
	NGameMain::FOptions Options; // エディターのウィンドウ設定を維持したまま対象ゲームの描画品質を合わせる。
	Options.PreferredGraphicsAPI = "DX12"; // 自動選択では屈折や水深を表示できる実装を優先する。
	const auto Requested = NCommandLine::GetValue( "assets" ); // 通常起動でもアセット管理と同じ親フォルダーを探す。
	const auto Assets = NFileSystem::FindDirectory( Requested.IsSet() && !Requested->IsEmpty() ? Requested.GetValue() : FString( "Assets" ) ); // 編集先の画面サイズは使わない。
	if ( Assets.IsSet() )
	{
		Options.ProjectRenderingConfigFile = NFileSystem::GetFullPath( Assets.GetValue() / "../Config/ScreenConfig.json" );
	}
	return NGameMain::RunGame<CEditorApplication>( Options );
}
