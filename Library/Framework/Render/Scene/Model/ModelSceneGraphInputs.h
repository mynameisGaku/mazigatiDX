// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/Callable.h"
#include "Library/Framework/Render/Types/ImageTypes.h"

class CGBuffer;
class CRenderGraphBuilder;

// モデルビューのパスを組み立てる間だけ借りる画像。方式と材質により存在しない画像は無効。
struct FModelSceneGraphInputs
{
	FImageHandle Color; // 照明と半透明を合成する HDR 画像。
	FImageHandle DepthOwner; // 共有する D32 を所有する画像。Forward 系では Color と同じ。
	const CGBuffer* GBuffer = nullptr; // Deferred 系だけが使う四枚の面情報。
	FImageHandle LightList; // 区画別のライト一覧。全灯評価なら無効。
	FImageHandle OpaqueDepth; // 屈折などが必要とする場合の線形深度。
};

// 標準パスの登録後に一度呼ぶ。追加・置換に失敗した場合は false を返す。
using ModelSceneGraphSetup = TCallable<bool( CRenderGraphBuilder&, const FModelSceneGraphInputs& )>;
