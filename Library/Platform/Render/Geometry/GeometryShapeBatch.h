// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Platform/Render/Geometry/GeometryOcclusionCulling.h"
#include "Library/Platform/Render/Geometry/GeometryVertexSubmitter.h"

// 連続して来た、同じ状態の立体図形（立方体・球・カプセル・円錐の、面を塗るもの）の三角形を、1 回の描画にまとめる。
// 図形ごとに描画を出すと、1 回ごとに、定数の組み立て・命令の複写・待ち行列への積み込み・転送領域の確保・描画の記録が要る（立方体 5000 個で、1 個あたり 約 2.6 マイクロ秒）。
// 同じ状態（ワールド・カメラ・ライト・フォグ・深度・合成・明るさ）で、続けて来た図形は、三角形を並べて 1 回で描いても、同じ画素になる（1 回の描画の中の三角形は、並べた順に描かれる）。
// 状態を替える命令や、ほかの種類の描画が来たら、その前に、まとめたものを描く（呼び出し側が Flush を呼ぶ。命令の列の終わりにも）。
// まとめるのは、SetEnabled( true ) にしたときだけ。既定は、まとめない（図形ごとに、すぐ描く）。
class CGeometryShapeBatch
{
public:
	CGeometryShapeBatch( CGeometryVertexSubmitter& InSubmitter, CGeometryOcclusionCulling& InOcclusion );
	~CGeometryShapeBatch();
	// まとめるか切り替える（既定は、まとめない）。まとめたものがあれば、先に描く。
	void SetEnabled( bool bInEnabled );
	// 三角形のリスト（3 の倍数の頂点）を、まとめる列へ足す。まとめない設定のとき、1 回では大きすぎる図形のときは false を返し、何も足さない
	// （呼び出し側が、直接描く。それまでにまとめたものは、順序を保つため、先に描いてある）。
	bool Add( const TArray<FDrawVertex3D>& Vertices, FDrawRgb Bright, int32 Alpha, bool bAlphaBlend );
	// まとめたものを、1 回の描画として出す（空なら、何もしない）。出せなかったときは、図形ごとに出し直す（描けた図形は、これまでどおり描ける）。
	void Flush();
	// 命令が、この列へ足せる種類か（面を塗る立方体・球・カプセル・円錐）。
	static bool CanBatch( const FDrawCommandView& View );

private:
	// まとめた列の中の、図形 1 つの範囲（頂点の位置と数）。まとめて出せなかったとき、図形ごとに出し直すために覚える。
	struct FShapeRange
	{
		int32 First = 0;
		int32 Count = 0;
	};

	CGeometryOcclusionCulling& Occlusion; // 記録済みの図形を覚える役割。
	CGeometryVertexSubmitter& Submitter; // 頂点を出す役割。
	bool bEnabled = false; // まとめるか。
	TArray<FDrawVertex3D> Pending; // まとめた三角形の頂点（領域は、描くたびに残す）。
	TArray<FShapeRange> Ranges; // Pending の中の、図形ごとの範囲。
	FDrawRgb PendingBright; // まとめた図形に共通の明るさ。
	int32 PendingAlpha = 255; // まとめた図形に共通のアルファ。
	bool bPendingAlphaBlend = false; // まとめた図形に共通の合成。
};
