// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Render/DrawVertex3D.h"
#include "Library/Core/Render/GeometryDrawState.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Math/Vector3.h"

// ローカルの点から、クリップ座標（透視除算の前）と、その誤差の上限を求める変換。
// 誤差の上限は、GPU が同じ点から計算するクリップ座標が、Clip で求めた値からずれうる量（行列を掛ける順序と、float の丸めの違い）。
// ローカルの (|x|, |y|, |z|, 1) に Error を掛けて、成分ごとに求める。
struct FOcclusionTransform
{
	float64 Clip[4][4] = {}; // ローカルの (x, y, z, 1) から、クリップ座標 (x, y, z, w) への行列（行ベクトルに右から掛ける）。
	float64 Error[4][4] = {}; // ローカルの (|x|, |y|, |z|, 1) から、クリップ座標の成分ごとの誤差の上限への行列（どれも 0 以上）。
};

// 同じフレームの遮蔽カリング（先に描いた不透明な面に、完全に隠れる物を、描かずに省く）に使う、CPU の深度の上限。
// 画面を CellSize 画素四方の升目に分け、升目ごとに、全画素の上限と、一部の画素（印）の上限を覚える。
// 上限の意味: GPU の深度バッファの値は、その画素で、覚えた値以下（覚えていない画素は、無限大）。
// 深度を比べて書く不透明な三角形を覚えるたびに、GPU が必ず塗る画素（画素の中心が、位置の誤差の分だけ内側にある画素）を求め、その画素の上限を、三角形の深度の最大（と誤差）まで下げる。
// 1 つの描画の中で、隣の三角形と共有する辺（同じ位置の 2 頂点を、逆の向きにたどる辺）は、GPU もどちらかの三角形で隙間なく塗るので、内側へ寄せない（継ぎ目に、覆わない画素の筋が残らない）。
// 後から描く物の箱が、重なるすべての画素の上限より、確かに奥なら、その物の画素は、GPU の深度の比較を 1 つも通らない（IsHidden）。
// 深度が、比べて書く描画以外で変わりうるとき（消去・描画先の切り替え・クリップの変更・中の分からない描画）は、呼び出し側が、覚えた面を忘れさせる（Prepare・Forget）。
// 答えは、いつも安全な側: 見える物を「隠れる」とは答えない（隠れる物を「隠れない」と答えることはあるが、絵は変わらない）。
// 前提: 1 画素 1 サンプル（MSAA なし）で、画素の中心で塗るかを決める。ビューポートは描画先の全体（深度 0 〜 1）で、深度のクリップが有効。
class CGeometryOcclusionBuffer
{
public:
	static constexpr int32 CellSize = 8; // 升目の一辺（画素）。升目の画素の印を 64 bit で持つ（bit = 行 * 8 + 列）。
	static constexpr int32 MaxTrianglesPerDraw = 4096; // 1 つの描画で覚える三角形の上限（超える描画は、覚えない。CPU の手間を抑える）。
	static constexpr int32 MaxSize = 8192; // 覚える描画先の幅・高さの上限（画素）。超える描画先では、何も覚えない。

	// 描画先の大きさ（画素）と、覚えた面の持ち主（描画先と、その深度のバージョン）を合わせる。どれかが替われば、覚えた面を忘れる。
	// 大きさが正でない・大きすぎるときは、何も覚えない（AddTriangles は何もせず、IsHidden は false）。升目の領域は、大きさが替わっても手放さない（描画先を行き来するたびに、作り直さない）。
	void Prepare( const void* InOwner, uint64 InVersion, int32 InWidth, int32 InHeight );
	// 覚えた面を、すべて忘れる（大きさと持ち主は保つ）。
	void Forget();
	// 覚えた面を描いた深度のバージョンを、InVersion に替える（忘れない）。呼び出し側が、その間の描画の深度への効き目を、すべて扱ったときだけ使う。
	void AdoptVersion( uint64 InVersion ) { Version = InVersion; }
	// 覚えた面を描いたときの、深度のバージョン。
	uint64 GetVersion() const { return Version; }
	// 面を 1 つも覚えていないか（そのときは、何も隠れない）。
	bool IsEmpty() const { return !bHasOccluders; }
	// 前に忘れてから覚えた三角形の数（覚える手間の上限を決めるため）。
	int32 GetNumRecordedTriangles() const { return NumRecordedTriangles; }
	// ローカルの箱 [Min, Max] が、画面で占める広さ（画素の数。箱の角を包む長方形を、画面の中に切り取った面積）の目安。覚える面を選ぶのに使う（正しさには使わない）。
	// 角のどれかが、カメラの面の近く・後ろにあるときは、画面の全体（大きい）と答える。値が有限でないときは 0。
	float64 GetScreenArea( const FOcclusionTransform& Transform, const FVector3& Min, const FVector3& Max ) const;
	// 1 つの描画の三角形を、深度を書く不透明な面として覚える。Indices が nullptr なら Vertices を 3 つずつ、そうでなければ Indices（NumIndices 個）を 3 つずつ、三角形にする。
	// 呼び出し側が保証すること: 深度を比べて（Less・LessEqual）書き、偏りは 0 以下で、画素を捨てない（画像を貼らない）。Alpha は、描くときのアルファ（0 〜 255）。
	// 頂点の Diffuse[3] * Alpha / 255（整数）が 0 になる頂点を含む三角形は、画素を捨てうるので、覚えない。Culling は、描くときの面の除去。
	// 近い面・遠い面の外の部分は、切り取ってから覚える。三角形が多すぎる・添字が範囲の外を指す描画は、何も覚えない。
	void AddTriangles( const FOcclusionTransform& Transform, const FDrawVertex3D* Vertices, int32 NumVertices, const uint32* Indices, int32 NumIndices, int32 Alpha, EGeometryCulling Culling );
	// ローカルの箱 [Min, Max] の中にある物が、覚えた面の確かに奥にあり、GPU の深度の比較（Less・LessEqual・Equal）を 1 画素も通らないなら true。
	// ExpandPixels は、画面の範囲を広げる量（線の太さなど、箱の影の外へ出る画素）。箱の角のどれかが、カメラの面に近すぎる・後ろにある・値が有限でないときは、false。
	bool IsHidden( const FOcclusionTransform& Transform, const FVector3& Min, const FVector3& Max, float64 ExpandPixels ) const;
	// 画素 (X, Y) の深度の上限（検査のため）。覚えていない画素・範囲の外は、無限大。
	float32 GetPixelBound( int32 X, int32 Y ) const;
	// いまの描画先の幅・高さ（画素。何も覚えないときは 0）。
	int32 GetWidth() const { return Width; }
	int32 GetHeight() const { return Height; }

private:
	static constexpr int32 MaxPolygonPoints = 5; // 三角形を、近い面と遠い面で切り取ったときの、点の数の上限。

	// 升目 1 つ。PartialMask の画素の上限は PartialBound（Bound より小さいときだけ持つ）、そのほかの画素の上限は Bound。
	struct FCell
	{
		float32 Bound = TNumericLimits<float32>::Infinity(); // 升目の全画素の上限。
		float32 PartialBound = TNumericLimits<float32>::Infinity(); // PartialMask の画素の上限。
		uint64 PartialMask = 0; // Bound より小さい上限を持つ画素（全画素がそろったら、Bound へ移して空にする）。
	};
	// 画面の点（画素。左上が原点で、y は下向き）と、その誤差の上限。
	struct FScreenPoint
	{
		float64 X = 0.0; // 横の位置。
		float64 Y = 0.0; // 縦の位置。
		float64 Z = 0.0; // 深度（z / w）。
		float64 PositionError = 0.0; // GPU の位置とのずれの上限（画素。距離。GPU の丸めを含む）。
		float64 DepthError = 0.0; // GPU の深度とのずれの上限。
	};
	// 覚える多角形 1 つ（切り取らない三角形か、近い面・遠い面で切り取った凸多角形）。点は、画面上で時計回り（面積が正）にそろえる。
	struct FScreenPolygon
	{
		FScreenPoint Points[MaxPolygonPoints]; // 画面の点。
		int32 NumPoints = 0; // 点の数（3 〜 MaxPolygonPoints）。
		const float32* Keys[3] = {}; // 切り取らない三角形の、点ごとのローカルの位置（共有する辺を探す鍵）。
		int32 Neighbors[MaxPolygonPoints] = { -1, -1, -1, -1, -1 }; // 辺 k（点 k から点 k + 1）を、逆の向きにたどる三角形（-1 は、なし）。
		int32 NeighborEdges[MaxPolygonPoints] = { -1, -1, -1, -1, -1 }; // その三角形の、同じ辺の番号。
		float64 Area2 = 0.0; // 面積の 2 倍（正）。
		float64 PlaneX = 0.0; // 深度の平面 Z = PlaneX * x + PlaneY * y + PlaneConstant の係数。
		float64 PlaneY = 0.0;
		float64 PlaneConstant = 0.0;
		float64 PlaneMargin = 0.0; // 多角形の上で、GPU の深度と平面の差の上限（補間の丸めは DepthRounding）。
		float64 Gradient = 0.0; // 平面の傾きの大きさ（|PlaneX| + |PlaneY|。1 画素あたりの深度）。
		float64 PositionError = 0.0; // 点の位置の誤差の最大（画素）。
		float64 DepthCeiling = 0.0; // 点の深度と誤差の和の最大（GPU の深度は、多角形のどこでも、これ以下）。
		float64 DepthRounding = 0.0; // GPU が深度を補間するときの丸めの上限。
		float64 MinX = 0.0; // 点を包む箱（画素）。
		float64 MaxX = 0.0;
		float64 MinY = 0.0;
		float64 MaxY = 0.0;
		bool bClipped = false; // 近い面・遠い面で切り取ったか（GPU の深度が 0 〜 1 に収まる部分だけを覆う。辺を隣と共有しない）。
	};
	// 共有する辺を探す表の 1 つ（開番地法）。
	struct FEdgeSlot
	{
		uint64 Hash = 0; // 向きつきの辺（両端のローカルの位置）のハッシュ。
		int32 Polygon = -1; // その辺を最初に持った三角形（-1 は空き）。
		int32 Edge = -1; // その三角形の辺の番号。
	};

	// 三角形 1 つを、変換・切り取り・向きの検査をして、Polygons へ足す。
	void AddTriangle( const FOcclusionTransform& Transform, const FDrawVertex3D* const ( &Sources )[3], EGeometryCulling Culling );
	// クリップ座標の点を、画面の点にする。w が小さすぎる・値が有限でないときは false。
	bool Project( const float64 ( &Clip )[4], const float64 ( &Error )[4], FScreenPoint& Out ) const;
	// 多角形の向き（面の除去と、時計回りへの並べ替え）・深度の平面・誤差をそろえる。覚えられないときは false。
	bool FinishPolygon( FScreenPolygon& Polygon, EGeometryCulling Culling ) const;
	// 切り取らない三角形どうしで、逆の向きにたどる辺を探し、隣として結ぶ。
	void FindNeighbors();
	// Polygons[Index] が必ず塗る画素を求め、升目へ書く。
	void RasterizePolygon( int32 Index );
	// 升目 (CellX, CellY) の、印 Mask の画素の上限を、Value 以下にする。
	void Merge( int32 CellX, int32 CellY, uint64 Mask, float32 Value );
	// 升目 (CellX, CellY) の画素のうち、描画先の中にある画素の印。
	uint64 GetCellPixels( int32 CellX, int32 CellY ) const;

	TArray<FCell> Cells; // 升目（行ごとに並べる。先頭の CellsX * CellsY 個を使う。忘れているあいだ、どの升目も、覚えていない状態）。
	TArray<FScreenPolygon> Polygons; // 1 つの描画の、覚える多角形（使い回す作業用）。
	TArray<FEdgeSlot> EdgeSlots; // 共有する辺を探す表（使い回す作業用）。
	int32 Width = 0; // 描画先の幅（画素）。
	int32 Height = 0; // 描画先の高さ（画素）。
	int32 CellsX = 0; // 横の升目の数。
	int32 CellsY = 0; // 縦の升目の数。
	const void* Owner = nullptr; // 覚えた面を描いた描画先（比べるだけで、触らない）。
	uint64 Version = 0; // 覚えた面を描いたときの、深度のバージョン。
	int32 DirtyMinX = TNumericLimits<int32>::Max(); // 前に忘れてから書いた升目の範囲（忘れるとき、ここだけを戻す）。
	int32 DirtyMinY = TNumericLimits<int32>::Max();
	int32 DirtyMaxX = -1;
	int32 DirtyMaxY = -1;
	int32 NumRecordedTriangles = 0; // 前に忘れてから覚えた三角形の数。
	bool bHasOccluders = false; // 面を 1 つでも覚えたか。
};
