// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/Callable.h"
#include "Library/Framework/Render/Types/ImageTypes.h"

#include "SceneRenderPath.h"

class CModelSceneRenderer;
class CModelSceneCommands;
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
	const CModelSceneRenderer* Renderer = nullptr; // 複数ビューのうち対象のビューを識別する。
	const CModelSceneCommands* Scene = nullptr; // このビューのカメラと表示寸法を参照する。
	ESceneRenderPath Path = ESceneRenderPath::Forward; // 今回選択した描画方式。
	bool bCompositeToOutput = false; // 色を呼び出し元の描画先まで合成するか。
};

// 描画段階の境界または標準パスの登録後に呼ぶ。追加・置換に失敗した場合は false を返す。
using ModelSceneGraphSetup = TCallable<bool( CRenderGraphBuilder&, const FModelSceneGraphInputs& )>;
