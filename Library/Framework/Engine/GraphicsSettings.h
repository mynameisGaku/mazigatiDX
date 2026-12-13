// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Engine/BackendInfo.h"

namespace NJson
{
	class CJsonObject;
}

// プロジェクトで次回起動時に使う描画 API と DX12 の見た目。現在のデバイスやシーンの描画方式は変更しない。
namespace NGraphicsSettings
{
	// 読み込んだ画面設定から選択名を返す。省略時は Auto、不正な型は空文字列。
	FString Read( const NJson::CJsonObject& Config );
	// エディターで既存の設定を開く。読めない場合や設定値が壊れている場合は失敗する。
	bool Load( const FString& Path, FString& OutName );
	// ゲームスレッドで次回起動時の選択だけを保存する。未対応の名前、読み書きの失敗では元のファイルを維持する。
	bool Save( const FString& Path, const FString& Name );

	// DX12 の見た目を小文字で返す。省略時は compat、型や名前が不正なら空文字列。
	FString ReadLook( const NJson::CJsonObject& Config );
	// 対象プロジェクトから見た目を読む。読めない場合や値が不正な場合は失敗する。
	bool LoadLook( const FString& Path, FString& OutName );
	// 次回の DX12 起動に使う見た目だけを保存する。未知の名前や壊れた設定は上書きしない。
	bool SaveLook( const FString& Path, const FString& Name );
}
