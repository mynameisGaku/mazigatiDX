// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

class CScene;

// 通常表示の一つのシーンと、画面への出力範囲。描画中だけ参照できる。
struct FSceneRenderInputs
{
	const CScene* Scene = nullptr; // シーンを重ねる場合に処理の対象を選ぶ。
	int32 Width = 0; // 画面の幅。寸法を取得できない場合は 0。
	int32 Height = 0; // 画面の高さ。寸法を取得できない場合は 0。
};
