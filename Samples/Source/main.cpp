// SPDX-License-Identifier: MIT
#include "Library/Framework/Engine/GameMain.h"
#include "Source/Application/SamplesApplication.h"

// アプリの入口。ウィンドウの設定は Config/ScreenConfig.json から読み込まれる（無ければ既定値）
int main()
{
	NGameMain::FOptions Options; // 共通出力先から起動してもゲーム本体の画面設定を使わない。
	const FString Root = CSamplesApplication::FindSampleRoot(); // サンプルの素材と設定を同じ場所から読む。
	if ( !Root.IsEmpty() )
	{
		// 設定がない場合は既定値を使い、別のゲームの設定を探さない。
		Options.ScreenConfigFile = Root / Options.ScreenConfigFile;
	}
	return NGameMain::RunGame<CSamplesApplication>( Options );
}
