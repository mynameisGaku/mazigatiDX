// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Platform/Render/Geometry/GeometryExecution.h"

// 視野（カメラが映す範囲）の完全に外にある図形を、描かずに省くための判定。
// 図形のローカルの箱を、描くときと同じ変換（ワールド・ビュー・射影・画面のずれ）で、クリップ座標の 6 つの面（左・右・下・上・近い・遠い）と比べる。
// 箱が、1 つの面の外へ完全に出ていれば、画面に 1 画素も出ない。見える物は、必ず「外ではない」と答える（外なのに「外ではない」と答えることはあるが、絵は変わらない）。
// 影の絵を描いている間は、光から見た範囲が必要なので、判定しない（いつも false）。
class CGeometryViewCulling
{
public:
	explicit CGeometryViewCulling( FGeometryExecution& InRun );
	// ローカルの、軸に平行な箱 [Min, Max] が、いまのカメラの視野の完全に外なら true（描かずに省いてよい）。
	// 判定できないとき（切ってある・影の絵を描いている・カメラや描画先が使えない）は false（描く）。値が有限でないときも、描く側の検査に任せるので false。
	bool IsOutsideView( const FVector3& Min, const FVector3& Max ) const;
	// Run.ViewProjection（と ViewProjectionMagnitude）を、いまのカメラと描画先の大きさのものにする（替わったときだけ作り直す）。カメラや描画先が使えないときは false。
	bool PrepareViewProjection() const;

private:
	// 描画先の大きさとカメラから、判定に使う行列を作り直す（カメラの命令か、描画先の大きさが替わったときだけ呼ばれる）。
	void UpdateViewProjection( int32 Width, int32 Height ) const;

	FGeometryExecution& Run; // このSpanだけの3Dの状態と、借りた実行先。
};
