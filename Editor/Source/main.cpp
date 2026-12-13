#include "Library/Framework/Engine/GameMain.h"
#include "Source/Application/EditorApplication.h"
#include "Library/Platform/System/CommandLine.h"
#include "Library/Platform/System/FileSystem.h"

// エディタ専用の実行ファイルの入口。ウィンドウの設定は Config/ScreenConfig.json から読み込まれる（無ければ既定値）
int main()
{
	NGameMain::FOptions Options; // エディターのウィンドウ設定を維持したまま対象ゲームの描画品質を合わせる。
	if ( const auto Assets = NCommandLine::GetValue( "assets" ); Assets.IsSet() && !Assets->IsEmpty() )
	{
		Options.RenderLookConfigFile = NFileSystem::GetFullPath( Assets.GetValue() / "../Config/ScreenConfig.json" );
	}
	return NGameMain::RunGame<CEditorApplication>( Options );
}
