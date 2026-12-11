// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/TypeDefinition.h"

// 静的モデルの面が参照する、照明前の材質色・借用画像・描画指定。
struct FStaticModelSurfaceMaterial
{
	float32 Diffuse[4] = { 1.0f, 1.0f, 1.0f, 1.0f };  // 元材質の拡散色RGBA。頂点reference色へ重ねて掛けない
	int32 BorrowedDiffuseTexture = -1;                 // 元モデルが所有する拡散画像handle。削除しない
	bool bDoubleSided = false; // 元材質で両面を描く指定。
	float32 OpacityCutoff = -1.0f; // 不透明度がこの値未満の画素を除く。0～1で指定し、-1なら切り抜かない。
	bool bTranslucent = false; // 材質が半透明合成を明示したか。切り抜きとは同時に指定できない。
};
