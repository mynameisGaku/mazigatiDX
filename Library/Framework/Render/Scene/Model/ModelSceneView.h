// SPDX-License-Identifier: MIT
#pragma once

#include "ModelSceneCommands.h"
#include "ModelSceneRenderer.h"

struct FColor32;

// 描画命令の取り込みと、選択した方式で使うビューの描画先を所有する。
class CModelSceneView
{
public:
	// ゲームスレッドでオブジェクト描画を取り込み、現在の画面に貼る。変換できない範囲や準備の失敗はfalseで返す。
	// bDepthPrepass を切り替えると、先行パスの有無に合わせてビューを作り直す。
	bool Record( TArrayView<const FDrawSpan> Spans, FDrawContext& Output, ESceneRenderPath Path, const FCamera& Camera, FColor32 Background, FString& OutError, CModelSceneGpuTimings* Timings = nullptr, const ModelSceneForwardOpaquePass& ForwardOpaque = {}, TArrayView<const FModelSceneSurfaceDraw> Surfaces = {}, TArrayView<const FModelSceneMaterialBinding> MaterialBindings = {}, const ModelSceneGraphSetup& SetupGraph = {}, bool bDepthPrepass = false, FSceneViewContext* ViewContext = nullptr );

	// 最後に取り込んだ個体数を返す。
	int32 GetNumModels() const { return Commands.GetNumModels(); }
	// 最後に取り込んだ、元の材質から置き換えた範囲数を返す。
	int32 GetNumBoundSurfaces() const { return Commands.GetBoundSurfaces().Num(); }
	// 表示中の版が使う描画先と、ライト一覧の計測を参照する。
	const CModelSceneRenderer& GetRenderer() const { return Renderer; }
	// 方式またはサイズによって描画先を作り直すたびに進む番号。
	uint64 GetGeneration() const { return Generation; }

private:
	CModelSceneCommands Commands; // フレーム間で共有する固定モデルの取り込み結果。
	CModelSceneRenderer Renderer; // 現在の方式と大きさに対応する描画先。
	ESceneRenderPath PreparedPath = ESceneRenderPath::Forward; // Rendererの描画先を作った方式。
	uint64 Generation = 0; // 初回は0。画面側の計測表示も描画先と同時に更新できる。
};
