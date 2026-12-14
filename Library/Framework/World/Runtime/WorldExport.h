// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/String.h"

class CScene;
struct FWorldDefinition;

namespace NWorld
{
	// ビルド時専用。ゲームの実行ファイルと同じ Intermediate 配下にエディター取り込み用の配置を公開する。
	bool PublishInitialWorld( const FWorldDefinition& World );

	// 検証した配置をアセットルートからの相対名で新規作成する。既存のファイルや範囲外への出力は拒否する。
	bool ExportWorld( const FString& AssetRoot, const FString& Path, const FWorldDefinition& World, FString& OutError );

	// ゲームスレッドで現在のシーンを取り込み、実行中のゲームの Assets に書き出す。失敗時は理由を返す。
	bool ExportScene( const CScene& Scene, const FString& Path, FString& OutError );
}
