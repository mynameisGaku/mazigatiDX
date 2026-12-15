// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/Render/Camera/Billboard.h"
#include "Library/Core/Types/Callable.h"

struct FCamera;

struct FMaterialSceneState;
struct FMeshSurface;
struct FMeshRenderer;
class CSurfaceSceneCapture;
class CRenderTarget;

// 一画面の形状と看板を合成する。照明とカメラは記録を終えるまで呼び出し元が保持する。
class CMeshSurfacePass
{
public:
	// 同じ画面の全配置と子プレハブで一つの描画順を使う。
	explicit CMeshSurfacePass( const FMaterialSceneState& InScene, const CRenderTarget* InView = nullptr, CSurfaceSceneCapture* InCapture = nullptr, bool bInReflectionView = false );
	CMeshSurfacePass( FMaterialSceneState&&, const CRenderTarget* = nullptr, CSurfaceSceneCapture* = nullptr, bool = false ) = delete;

	// 深度付きの描画先が必要になる水やガラスの割り当てを調べる。
	static bool NeedsSceneInput( const FMeshRenderer& Mesh );

	// 不透明と切り抜きはその場で描き、半透明は後で描く。使えない表面では false を返す。
	bool RecordSurface( FDrawContext& Draw, const TSharedPtr<const FMeshSurface>& Surface, const FMatrix4x4& World, bool bTwoSided );
	// 看板を半透明の面と同じ順序に入れる。非表示の看板は無視する。
	void AddBillboard( const FBillboard& Billboard, const FTransform& World );
	// ガラスがある視点で、画面から外れた方向の反射を補う。撮影中の再帰は許さない。
	void RecordReflections( FDrawContext& Draw, const TCallable<bool( const FCamera&, int32 )>& DrawScene, uint32 Revision = 0 );
	// 通常の深度で不透明物を描いた後に呼ぶ。記録後に通常の深度と元の合成・面設定を戻す。
	void RecordTranslucency( FDrawContext& Draw );

private:
	// 画面上の重なりから必要な層数を見積もる。層を分けない場合はゼロ。
	int32 CountGlassLayers() const;
	// 一つ前の境界より手前の最遠面を選ぶ。記録できなければ空を返す。
	TSharedPtr<CRenderTarget> RecordGlassDepth( FDrawContext& Draw, int32 Slot, const TSharedPtr<CRenderTarget>& Previous ) const;
	// 各層の間に水を挟む。失敗時は呼び出し元が記録を取り消し、通常の描画順でやり直す。
	bool RecordOrdered( FDrawContext& Draw, FMaterialSceneState* Background, int32 Layers ) const;
	// 形状そのものはフレームごとに複製せず、配置と表裏だけを固定する。
	struct FPlacedSurface
	{
		TSharedPtr<const FMeshSurface> Surface; // 編集中に形状の一覧が更新されても保持する。
		FMatrix4x4 World; // モデル固有の補正を含む配置。
		EDrawCulling Culling; // 反転と両面指定を反映した面の向き。
		TSharedPtr<CRenderTarget> ReflectionAtlas; // この配置に最も近い撮影済みの六面。
		FVector3 ReflectionOrigin = FVector3::Zero; // 実際に六面を撮った位置。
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
	const CRenderTarget* View; // 不透明物を書いた描画先。画面に直接描くときは空。
	CSurfaceSceneCapture* Capture; // 一時画像の所有者。画面ごとに保持する。
	bool bReflectionView = false; // 六方向を撮るとき、ガラス自身や再帰する反射を取り除く。
	bool bNeedsDepth = false; // 前方距離を読む材質が一つでもあるか。
	bool bNeedsColor = false; // 背景色も必要な材質があるか。
	TArray<FPlacedSurface> Surfaces; // 不透明物の記録が終わるまで待つ面。
	TArray<FPlacedBoard> Boards; // 同じ画面内の看板。
	TArray<FSortKey> Order; // 面と看板をまとめた描画順。
};
