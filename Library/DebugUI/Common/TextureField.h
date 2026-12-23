// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/String.h"

class CAssetSubsystem;

//=============================================================================
// 画像を選ぶ欄
//   縮小表示・縮小表示つきの候補の一覧・コンテンツブラウザーからのドロップで選ぶ。
//   一覧に無いパスは、一覧の検索欄に書いて使える。
//=============================================================================
namespace NDebugUI
{
	// プロジェクトの画像と、エンジン組み込みの画像（"Engine:/..."）のパス
	TArray<FString> ListTextureFiles( const CAssetSubsystem& Assets );

	// 選ぶか外したときに Path を変えて true。NoneText は、画像を使わないときの表示
	bool TextureField( const char* Label, FString& Path, const TArray<FString>& Files, const char* NoneText );

	// 毎フレーム 1 回呼ぶ。しばらく見せていない縮小表示の画像を手放す
	void TickTextureThumbnails();
	// 描画の後始末より前に呼ぶ
	void ClearTextureThumbnails();
}
