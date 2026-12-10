// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/TypeDefinition.h"

struct FStaticModelDrawView;
struct FMatrix4x4;
struct FCameraViewport;

namespace NStaticModelLod
{
	// 基準形状の箱を描画先へ投影し、長辺が画面高さに占める割合から詳細度を選ぶ。
	// 段0は元の形状。箱が近い面に触れる場合や、有効な段・投影を持たない場合も0を返す。
	int32 SelectLevel( const FStaticModelDrawView& Model, const FMatrix4x4& LocalToClip, const FCameraViewport& Viewport );
}
