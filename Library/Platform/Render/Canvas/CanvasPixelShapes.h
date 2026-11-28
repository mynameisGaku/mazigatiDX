// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Render/IRenderCanvas2D.h"
#include "Library/Core/Types/Numeric.h"

// DxLib の、整数座標の平らな図形（線・円・楕円・角丸の枠・三角形と四角形の枠）を、画素まで同じに描く。
// 規則は、DxLib の画像を測って決めた（Docs/DX12_HANDOFF.md の「2D 図形」の節）。変換なし・アンチエイリアスなしの命令だけが対象で、どの関数も、
// この規則で描いたら true、扱わない形（太い斜めの線・太い円の枠・大きすぎる図形など）は、何も描かずに false を返す（呼び出し側が、一般の経路で描く）。
class CCanvasPixelShapes
{
public:
	explicit CCanvasPixelShapes( IRenderCanvas2D& InCanvas );

	// 線（DrawLine）。太さ 1 は、幅 1.4 画素の帯（端点は画素の中心、終点側を半画素縮める）。軸に平行な線は、画素に揃えた帯。
	bool DrawLine( int32 X0, int32 Y0, int32 X1, int32 Y1, FColor32 Color, int32 Thickness ) const;
	// 円（DrawCircle）。塗りつぶしと、太さ 1 の枠（中点円アルゴリズム。枠は、塗りつぶした形の境界の 1 画素）。
	bool DrawCircle( int32 X, int32 Y, int32 Radius, FColor32 Color, bool bFill, int32 Thickness ) const;
	// 楕円（DrawOval）。塗りつぶしと、太さ 1 の枠。
	bool DrawOval( int32 X, int32 Y, int32 Rx, int32 Ry, FColor32 Color, bool bFill, int32 Thickness ) const;
	// 角丸の四角形（DrawRoundRect）。塗りつぶしと、枠（矩形の内側の、塗りつぶした形の境界の 1 画素）。丸みなしは、一般の経路。
	bool DrawRoundBox( int32 X0, int32 Y0, int32 X1, int32 Y1, int32 Rx, int32 Ry, FColor32 Color, bool bFill ) const;
	// 三角形・四角形（DrawTriangle / DrawQuadrangle）の枠。頂点を中心にした、幅 1.4 画素の帯を、辺ごとに引く。Count は 3 か 4。
	bool DrawPolygonFrame( const int32* Points, int32 Count, FColor32 Color ) const;

private:
	IRenderCanvas2D& Canvas; // 借用する 2D の描画先。
};
