// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Interfaces/Render/IDrawExecutor.h"
#include "Library/Framework/Render/Mesh/ModelPoseSnapshot.h"
#include "Library/Framework/Render/Mesh/ShaderMeshSnapshot.h"
#include "Library/Framework/Scene/Scene.h"

// シーンのオブジェクトと描画システムが順に渡す命令を一時的に保持し、ビューの記録か元の個別実行を選ぶ。
class CSceneObjectDrawPass final : public IDrawExecutor
{
public:
	// 関数と、フレーム間で再利用する記録用の領域を所有する。
	explicit CSceneObjectDrawPass( CScene::FObjectDrawPass InPass );
	// 主ビューを構築する場合だけ、今回のシーンの登録先も渡す。
	explicit CSceneObjectDrawPass( CScene::FSceneViewPass InPass );
	// この処理がシーン共通の描画段階へ参加するかを返す。
	bool HasSceneView() const { return !!ViewPass; }
	// 再入した描画にはこの記録領域を使わず、元の実行先を使用する。
	bool IsRecording() const { return Destination != nullptr; }
	// オブジェクトの描画を一度記録し、成功した置換出力か元の独立した各範囲を実行する。
	void Run( IDrawExecutor& Executor, const TCallable<void( IDrawExecutor*, FDrawBuffer& )>& DrawObjects, FSceneViewContext* View = nullptr, FString* OutError = nullptr );
	// 一時ワードと付属の形状・姿勢を所有する。収集上限に達した場合は元の順序で実行を続ける。
	void Execute( const FDrawSpan& Span ) override;

private:
	// 一つの独立した実行範囲と、必要な場合だけその範囲で借りていた所有値を参照する番号。
	struct FRange
	{
		int32 End = 0; // ワード列の終端（次の範囲の先頭）。
		int32 Resources = INDEX_NONE; // ここで複写した一時資源の参照の位置。
		int32 Mesh = INDEX_NONE; // この範囲が借りていた形状の番号。
		int32 Pose = INDEX_NONE; // この範囲が借りていた姿勢の番号。
	};

	// 保持したワード・形状の位置が確定してから、元の並びと境界で参照を組み直す。
	void MakeSpans();
	// 元の実行先へ、保持した範囲を一つずつ引き渡す。
	void Replay() const;
	// 再入を解除し、保持した資源への参照をこの描画の終了時に手放す。
	void End();

	CScene::FSceneViewPass ViewPass; // 主ビューを組み立てる場合だけ使う。
	CScene::FObjectDrawPass Pass; // ゲームが登録したビューの処理。
	IDrawExecutor* Destination = nullptr; // 記録中だけ有効な、実際の描画先。
	FDrawBuffer ObjectCommands; // オブジェクト一つ分の記録先。撮影用の再入とは分離する。
	FDrawBuffer Output; // ビューの記録が成功した場合だけ実行する出力。
	TArray<uint32> Words; // 収集した全範囲の命令を連続して所有する。
	TArray<FDrawResourceOwners> Owners; // 元の命令バッファが空になっても再生終了まで保持する。
	TArray<FRange> Ranges; // 元の独立した実行の境界。
	TArray<FShaderMeshSnapshot> Meshes; // 借用参照のあった範囲の不変形状を共有する。
	TArray<FModelPoseSnapshot> Poses; // 借用参照のあった範囲の不変姿勢を共有する。
	TArray<FDrawSpan> Spans; // ワード・所有が揃った後だけ有効な関数引数。
	bool bReplayDirectly = false; // 上限を超えたフレームの残りは通常の実行先へ直接渡す。
};
