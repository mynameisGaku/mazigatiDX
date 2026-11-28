// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/Numeric.h"

// DxLib の、アンチエイリアスつきの図形（DrawLineAA・DrawCircleAA・DrawOvalAA・DrawTriangleAA・DrawQuadrangleAA・DrawRoundRectAA）の、位置と太さの決まり。
// 描画先（IRenderCanvas2D）は、図形の面積から端の濃さを決めるので、DxLib の画像を測って決めた値へ、座標・半径・太さを直してから渡す（Docs/DX12_HANDOFF.md の「AA の図形」の節）。
// どの値も、DxLib の画像との差が最も小さくなるように決めた近似で、画素まで同じにはならない（DxLib は、端の濃さを 16 段階ほどに丸め、太さによって帯の位置が不規則に動く）。
namespace NCanvasAntiAliasRules
{
	// 輪郭の帯。Inset: 縁（多角形の辺・円の半径）から、帯の中心線を、内側へ寄せる量（負なら外側）。Width: 帯の幅。
	struct FFrameBand
	{
		float32 Inset = 0;
		float32 Width = 1;
	};

	// 線・円・楕円の座標は、画素の中心を整数にしている（DxLib は、座標に半画素を足したように描く）。
	constexpr float32 PointShift = 0.5f;
	// 塗りつぶした円・楕円（多角形）の、外接する半径は、半径にこの量を足した値。
	constexpr float32 FillSpread = 0.5f;

	// 円・楕円の輪郭。外側は、半径に太さの半分を足した多角形で、帯の幅は太さ（1.2 より細いときは 1.2）。Inset は、その帯の中心線を、半径から内側へ寄せる量。
	FFrameBand GetCurveFrameBand( float32 Thickness );
	// 円・楕円の多角形の分割数。Requested が 0 のときは、1 辺のたわみが 0.25 画素以下になる数（DxLib へ渡す数と同じ）。
	int32 GetSegments( float32 Radius, int32 Requested );
	// 多角形の頂点の方向に測った帯の幅 Width を、辺に垂直な向きの幅へ直す（描画先は、辺に垂直な幅で帯を作る）。
	float32 GetEdgeWidth( float32 Width, int32 Segments );
	// 三角形・四角形の輪郭。太さ 1 以下は、辺から内側へ幅 1 の帯。1 より太く 2.5 より細いときは、辺を中心にした太さのままの帯（DxLib は不規則）。2.5 以上は、辺の外へ (太さ - 1) / 2、内へ 太さ / 2 - 0.19 まで。
	FFrameBand GetPolygonFrameBand( float32 Thickness );
	// 角丸の輪郭。太さ 1 以下は、辺から内側へ幅 1.25 の帯。それより太いときは、辺を中心にした太さのままの帯。
	FFrameBand GetRoundBoxFrameBand( float32 Thickness );

	// 線の端点（Result は X0, Y0, X1, Y1 の順）。始点も終点も半画素ずらし、終点は、さらに半画素だけ手前へ縮める（整数座標の線と同じ）。長さが 0 の線は、false。
	bool GetLineSegment( float32 X0, float32 Y0, float32 X1, float32 Y1, float32 ( &Result )[4] );
	// 凸な多角形（点列は XY の順で、Count 個）の各辺を、内側へ Inset だけ動かした点列を、Result（Count * 2 個）へ作る。隣り合う辺の交点を頂点にする。つぶれる・向きが変わるときは false。
	bool InsetPolygon( const float32* Points, int32 Count, float32 Inset, float32* Result );
}
