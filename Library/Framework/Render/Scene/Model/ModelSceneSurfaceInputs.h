// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"

class CRenderTarget;
struct FCamera;
struct FCameraViewport;

// 半透明の特殊材質を描く位置で、その材質から読める場面の画像。
struct FModelSceneSurfaceInputs
{
	const FCamera& Camera; // 通常モデルと同じ透視カメラ。
	const FCameraViewport& Viewport; // 画像と同じ画素数。
	const TSharedPtr<CRenderTarget>& OpaqueDepth; // 不透明面の線形深度を Far で割った値。未要求なら空。
	const TSharedPtr<CRenderTarget>& BackgroundColor; // 現在の材質より奥まで合成した色の複製。未要求なら空。
};
