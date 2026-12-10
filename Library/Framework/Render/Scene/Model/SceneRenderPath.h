// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/TypeDefinition.h"

class FString;

// 一つのシーンで不透明モデルに光を当てる方式。
enum class ESceneRenderPath : uint8
{
	Forward, // モデルの描画中にすべての光を評価する。
	ForwardPlus, // モデルの描画中にその区画へ届く光を評価する。
	Deferred, // 面の情報を蓄えてから、すべての光を評価する。
	DeferredPlus, // 面の情報を蓄えてから、その区画へ届く光を評価する。
};

namespace NSceneRenderPath
{
	// 設定・診断に使う方式名を返す。範囲外の列挙値は invalid。
	const char* GetName( ESceneRenderPath Path );
	// 方式名を読み取る。未知の文字列では OutPath を変更しない。
	bool TryParse( const FString& Name, ESceneRenderPath& OutPath );
}
