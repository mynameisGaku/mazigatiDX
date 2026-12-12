// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Optional.h"
#include "Library/Core/Render/Scene/SceneDrawClass.h"
#include "Library/Core/Types/Callable.h"
#include "Library/Math/Vector3.h"

class FDrawContext;
struct FModelSceneSurfaceInputs;

// モデルビューの色の描画先へ直接記録する、一つの特殊材質の範囲。
struct FModelSceneSurfaceDraw
{
	ESceneDrawClass Class = ESceneDrawClass::Opaque; // 不透明と切り抜きは深度を書き、半透明は深度を読む。
	FVector3 WorldCenter = FVector3::Zero; // 半透明の順番を決める世界座標の中心。
	bool bNeedsOpaqueDepth = false; // 半透明の材質が、不透明面までの距離を読むか。
	bool bNeedsBackgroundColor = false; // 半透明の材質が、描画直前の場面の色を読むか。
	// シェーダーと三次元形状だけを記録する。失敗時は false を返す。再試行される場合がある。
	TCallable<bool( FDrawContext&, const FModelSceneSurfaceInputs& )> Record;
	TOptional<float32> SortDepth; // 設定時は通常モデルの描画キーと同じカメラ前方の奥行きを使う。
	bool bStandardModel = false; // 固定モデルの標準材質。深度を書くときは G-buffer に格納できる。
};
