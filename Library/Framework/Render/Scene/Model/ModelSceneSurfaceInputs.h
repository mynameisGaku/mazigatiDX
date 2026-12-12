// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/ArrayView.h"
#include "Library/Core/Memory/SharedPtr.h"

class CRenderTarget;
class CModelSceneLighting;
struct FCamera;
struct FCameraViewport;
struct FColor;
struct FLight;

// 半透明の特殊材質を描く位置で、その材質から読める場面の画像。
struct FModelSceneSurfaceInputs
{
	const FCamera& Camera; // 通常モデルと同じ透視カメラ。
	const FCameraViewport& Viewport; // 画像と同じ画素数。
	const TSharedPtr<CRenderTarget>& OpaqueDepth; // 不透明面の線形深度を Far で割った値。未要求なら空。
	const TSharedPtr<CRenderTarget>& BackgroundColor; // 現在の材質より奥まで合成した色の複製。未要求なら空。
	TArrayView<const FLight> Lights; // このビューで選んだ光。
	const FColor* Ambient = nullptr; // 光が直接当たらない部分の色。未指定なら材質の既定値を使う。
	const CModelSceneLighting* ModelLighting = nullptr; // 標準材質の Forward 描画で使うビューの照明。
	bool bWriteGBuffer = false; // 色を照明前の四枚へ出力する場合だけ有効。
};
