// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/String.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Framework/Render/Camera/Camera.h"

struct FWorldDefinition;

// 再生を始めた時点のワールドと視点。配置元の名前は入れ子の循環検査に使う。
struct FWorldPlaySnapshot
{
	// 編集中の定義をファイルに保存せず渡す。壊れた定義や視点なら空を返す。
	static FString Encode( const FWorldDefinition& World, const FString& Path, const FCamera& View );
	// 起動元が渡した形式とカメラを確認して復元する。失敗時は元の値を保つ。
	bool Decode( const FString& Text );

	TSharedPtr<FWorldDefinition> Definition; // ゲームの配置処理と共有する再生用の定義。
	FString WorldPath; // Assets からの相対名。未保存の新規ワールドなら空。
	FCamera Camera; // 再生を開始する視点。
};
