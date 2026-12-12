// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Engine/BackendInfo.h"

namespace NJson
{
	class CJsonObject;
}

// プロジェクトで次回起動時に使う描画 API。現在のデバイスやシーンの描画方式は変更しない。
namespace NGraphicsSettings
{
	// 読み込んだ画面設定から選択名を返す。省略時は Auto、不正な型は空文字列。
	FString Read( const NJson::CJsonObject& Config );
	// エディターで既存の設定を開く。読めない場合や設定値が壊れている場合は失敗する。
	bool Load( const FString& Path, FString& OutName );
	// ゲームスレッドで次回起動時の選択だけを保存する。未対応の名前、読み書きの失敗では元のファイルを維持する。
	bool Save( const FString& Path, const FString& Name );
}
