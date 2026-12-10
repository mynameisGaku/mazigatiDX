// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/TypeDefinition.h"

struct FStaticModelDrawView;
struct FMatrix4x4;
struct FCamera;
struct FCameraViewport;

namespace NStaticModelLod
{
	// 基準形状の箱を描画先へ投影し、長辺が画面高さに占める割合から詳細度を選ぶ。
	// 段0は元の形状。箱が近い面に触れる場合や、有効な段・投影を持たない場合も0を返す。
	int32 SelectLevel( const FStaticModelDrawView& Model, const FMatrix4x4& LocalToClip, const FCameraViewport& Viewport );
	// 表示カメラから、縦横を画面高さの単位にそろえた詳細度判定用の行列を作る。無効なカメラでは零行列。
	FMatrix4x4 BuildViewProjection( const FCamera& Camera );
	// 個体の配置と詳細度判定用の行列から、所有付きの固定形状を持つ段番号を返す。使える下位段がなければ0。
	int32 ResolveLevel( const FStaticModelDrawView& Base, const FMatrix4x4& World, const FMatrix4x4& LodViewProjection );
	// 個体の配置と表示カメラから選んだ形状・材質を Out に保持し、基準個体の不透明度を引き継ぐ。
	// 基準段・変形形状・無効な下位段では Base をそのまま返す。Out に Base 自身を指定してもよい。
	const FStaticModelDrawView& ResolveView( const FStaticModelDrawView& Base, const FMatrix4x4& World, const FMatrix4x4& LodViewProjection, FStaticModelDrawView& Out );
}
