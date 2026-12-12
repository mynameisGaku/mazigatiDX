// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/String.h"
#include "Library/Framework/Render/Types/ImageTypes.h"

// FDrawContext に記録する一つのパス。画像を取り込んだ後、参照する範囲を宣言する。
struct FRenderGraphDrawPassDesc
{
	FString Name; // 挿入・置換・失敗理由に使う名前。
	TArray<FImageHandle> Reads; // 先行パスか取り込み時に内容が必要な入力。
	TArray<FImageHandle> Writes; // 消去または全面上書きで内容を確定する画像。
	TArray<FImageHandle> Loads; // 既存の内容を残して追記する画像。
};
