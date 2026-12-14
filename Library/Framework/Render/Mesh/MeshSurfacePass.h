// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/Render/Camera/Billboard.h"

struct FMaterialSceneState;
struct FMeshSurface;

// 一画面の形状と看板を合成する。照明とカメラは記録を終えるまで呼び出し元が保持する。
class CMeshSurfacePass
{
public:
	// 同じ画面の全配置と子プレハブで一つの描画順を使う。
	explicit CMeshSurfacePass( const FMaterialSceneState& InScene );
	CMeshSurfacePass( FMaterialSceneState&& ) = delete;

	// 不透明と切り抜きはその場で描き、半透明は後で描く。使えない表面では false を返す。
	bool RecordSurface( FDrawContext& Draw, const TSharedPtr<const FMeshSurface>& Surface, const FMatrix4x4& World, bool bTwoSided );
	// 看板を半透明の面と同じ順序に入れる。非表示の看板は無視する。
	void AddBillboard( const FBillboard& Billboard, const FTransform& World );
	// 通常の深度で不透明物を描いた後に呼ぶ。記録後に通常の深度と元の合成・面設定を戻す。
	void RecordTranslucency( FDrawContext& Draw );

private:
	// 形状そのものはフレームごとに複製せず、配置と表裏だけを固定する。
	struct FPlacedSurface
	{
		TSharedPtr<const FMeshSurface> Surface; // 編集中に形状の一覧が更新されても保持する。
		FMatrix4x4 World; // モデル固有の補正を含む配置。
		EDrawCulling Culling; // 反転と両面指定を反映した面の向き。
	};

	// プレハブの展開中に作った一時的な看板も、合成まで保持する。
	struct FPlacedBoard
	{
		FBillboard Board; // 画像と表示範囲。
		FTransform World; // 親の姿勢を合成した配置。
	};

	// 大きな行列や画像の参照を入れ替えず、奥行きと添字だけを並べる。
	struct FSortKey
	{
		float32 Depth; // カメラの前方向に測った距離。
		int32 Ordinal; // 同じ距離では登録順を保つ。
		int32 Index; // 種類ごとの配列内の番号。
		bool bBoard; // 看板なら Boards、面なら Surfaces を参照する。
	};

	const FMaterialSceneState& Scene; // この画面のカメラと照明。
	TArray<FPlacedSurface> Surfaces; // 不透明物の記録が終わるまで待つ面。
	TArray<FPlacedBoard> Boards; // 同じ画面内の看板。
	TArray<FSortKey> Order; // 面と看板をまとめた描画順。
};
