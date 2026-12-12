// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Render/Scene/SceneDrawClass.h"
#include "Library/Core/Types/TypeDefinition.h"

// Surfaceの不透明度の扱い。Manualは呼び出し側が描画状態を指定する。
enum class EMaterialSurfaceBlend : uint8
{
	Manual, // 従来の定義と同じく、呼び出し側が分類する。
	Opaque, // 全画素を上書きし、深度を書く。
	Masked, // しきい値を超えた画素だけ上書きし、深度を書く。
	Translucent, // アルファ合成し、深度は読むだけ。
};

namespace NMaterialSurfaceBlend
{
	// 定義の分類を描画側へ渡す。Manual と範囲外では Out を変更せず false を返す。
	inline bool TryGetDrawClass( EMaterialSurfaceBlend Blend, ESceneDrawClass& Out )
	{
		switch ( Blend )
		{
		case EMaterialSurfaceBlend::Opaque: Out = ESceneDrawClass::Opaque; return true;
		case EMaterialSurfaceBlend::Masked: Out = ESceneDrawClass::Masked; return true;
		case EMaterialSurfaceBlend::Translucent: Out = ESceneDrawClass::Translucent; return true;
		default: return false;
		}
	}
}
