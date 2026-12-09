// SPDX-License-Identifier: MIT
#include "GeometryOcclusionBuffer.h"
#include "Library/Math/MathUtils.h"

// 正しさの考え方（見える物を省かないこと）:
// GPU が覚えた三角形を描いたあと、深度の比較（Less・LessEqual）と書き込みは、値を下げるだけなので、三角形が塗った画素の深度は、その画素での三角形の深度以下になる。
// 画素を塗るかは、画素の中心が三角形の中にあるかで決まる。こちらの点の位置は、GPU の点の位置から PositionError 以内にあるので、
// 「中心が、三角形の、共有しないどの辺からも誤差より離れている」画素は、GPU の三角形（か、共有する辺の向こうの隣の三角形）が必ず塗る
// （辺を誤差の分だけ動かしても、中心をまたがないので、中心を囲む回数が変わらない。共有する辺は、両側の三角形で同じ点なので、打ち消し合って動かない）。
// 深度: GPU の深度は、三角形の上で、GPU の点の深度の凸結合。こちらの平面 D との差は、点ごとの |深度の誤差| + 傾き * 位置の誤差 以下。
// 共有する辺の近くの画素は、隣の三角形が塗ることもあるので、隣の平面との差（傾き * 誤差）も足す。
namespace
{
	constexpr float64 RoundingUnit = 1.0 / 16777216.0; // float32 の丸めの単位（2 の -24 乗）。GPU の計算の丸めの目安。
	constexpr float64 MinW = 1.0e-9; // w の下限（これより小さい点は、カメラの面に近すぎて、画面の位置を確かに求められない）。
	constexpr float64 GpuPixelError = 1.0 / 64.0; // GPU が画面の位置を丸める量の上限（画素）。1/256 画素の格子へ寄せる量と、描ける範囲の外を切り取るときの丸めを含む。
	constexpr float64 SharedEdgeTolerance = 1.0e-7; // 共有する辺の、自分の側かの判定の許し（画素。倍精度の丸めだけ）。
	constexpr float64 MarginEpsilon = 1.0e-7; // 位置の誤差の余白に足す、小さな量（画素。倍精度の丸めだけ）。
	constexpr float64 MaxCornerRadius = 2.0; // 共有する辺の端の、覆わない円の半径の上限（画素）。超えるほど細い隣なら、その辺は共有しないとして扱う。
	constexpr float64 DepthRoundingBase = 2.0e-6; // GPU が深度を補間するときの丸めの、基本の量。
	constexpr float64 OccludeeDepthRounding = 8.0e-6; // 隠れるかを調べる物の深度の、補間の丸め（中の三角形の形が分からないので、多めに取る）。
	constexpr float64 KeyedDepthMargin = 1.0e-4; // 角の深度が、近い面・遠い面からこれだけ内側にある三角形は、GPU も切り取らない（切り取らずに覚え、辺を隣と共有する）。
	constexpr float64 InsideMargin = 1.0e-6; // 切り取った多角形で、GPU の深度が 0 〜 1 に収まると見なすための、深度の余白。
	constexpr float32 UnknownBound = TNumericLimits<float32>::Infinity(); // 覚えていない画素の上限。

	// クリップ座標の点と、成分ごとの誤差の上限。
	struct FClipVertex
	{
		float64 Clip[4] = { 0.0, 0.0, 0.0, 1.0 }; // クリップ座標 (x, y, z, w)。
		float64 Error[4] = { 0.0, 0.0, 0.0, 0.0 }; // 成分ごとの誤差の上限。
	};

	// 半平面 A * x + B * y + C >= 0（x, y は画素の中心）。
	struct FHalfPlane
	{
		float64 A = 0.0;
		float64 B = 0.0;
		float64 C = 0.0;
	};

	// 共有する辺の端のまわりの、覆わない円（辺 Edge から Reach 以内の帯の中だけ）。
	struct FCornerDisk
	{
		float64 X = 0.0; // 円の中心（辺の端）。
		float64 Y = 0.0;
		float64 Radius = 0.0; // 半径（画素）。
		int32 Edge = 0; // 共有する辺の番号。
	};

	// ローカルの点を、クリップ座標と誤差にする。値が有限でなければ false。
	bool TransformPoint( const FOcclusionTransform& Transform, const float32 ( &Position )[3], FClipVertex& Out )
	{
		const float64 Point[3] = { Position[0], Position[1], Position[2] };
		const float64 Magnitude[3] = { NMath::Abs( Point[0] ), NMath::Abs( Point[1] ), NMath::Abs( Point[2] ) };
		bool bFinite = true;
		for ( int32 Column = 0; Column < 4; ++Column )
		{
			Out.Clip[Column] = Point[0] * Transform.Clip[0][Column] + Point[1] * Transform.Clip[1][Column] + Point[2] * Transform.Clip[2][Column] + Transform.Clip[3][Column];
			Out.Error[Column] = Magnitude[0] * Transform.Error[0][Column] + Magnitude[1] * Transform.Error[1][Column] + Magnitude[2] * Transform.Error[2][Column] + Transform.Error[3][Column];
			bFinite = bFinite && NMath::IsFinite( Out.Clip[Column] ) && NMath::IsFinite( Out.Error[Column] );
		}
		return bFinite;
	}

	// 点の、近い面（z >= 0）か遠い面（z <= w）までの、内側を正とする距離。
	float64 GetPlaneDistance( const FClipVertex& Vertex, bool bFarPlane )
	{
		return bFarPlane ? Vertex.Clip[3] - Vertex.Clip[2] : Vertex.Clip[2];
	}

	// 凸多角形を、近い面か遠い面で切り取る（Sutherland-Hodgman）。Output は 2 * NumInput 個まで書く。
	// 切り取ってできた点の誤差は、両端の誤差の補間（GPU の三角形の、同じ割合の点とのずれ）に、GPU が切り取るときの丸めを足す。
	int32 ClipPolygon( const FClipVertex* Input, int32 NumInput, FClipVertex* Output, bool bFarPlane )
	{
		int32 NumOutput = 0;
		for ( int32 Index = 0; Index < NumInput; ++Index )
		{
			const FClipVertex& From = Input[Index];
			const FClipVertex& To = Input[( Index + 1 ) % NumInput];
			const float64 FromDistance = GetPlaneDistance( From, bFarPlane );
			const float64 ToDistance = GetPlaneDistance( To, bFarPlane );
			if ( FromDistance >= 0.0 )
			{
				Output[NumOutput++] = From;
			}
			if ( ( FromDistance >= 0.0 ) != ( ToDistance >= 0.0 ) )
			{
				const float64 T = FromDistance / ( FromDistance - ToDistance ); // 面と交わる位置（From から To へ、0 〜 1）。
				FClipVertex& Cut = Output[NumOutput++];
				for ( int32 Column = 0; Column < 4; ++Column )
				{
					Cut.Clip[Column] = From.Clip[Column] + T * ( To.Clip[Column] - From.Clip[Column] );
					Cut.Error[Column] = ( 1.0 - T ) * From.Error[Column] + T * To.Error[Column] + 8.0 * RoundingUnit * ( NMath::Abs( From.Clip[Column] ) + NMath::Abs( To.Clip[Column] ) );
				}
			}
		}
		return NumOutput;
	}

	// 倍精度の値を、それ以上で、いちばん近い float32 にする（上限は、丸めで下がってはいけない）。
	float32 RoundUpToFloat32( float64 Value )
	{
		float32 Rounded = static_cast<float32>( Value );
		if ( static_cast<float64>( Rounded ) < Value )
		{
			Rounded = NMath::NextAfter( Rounded, UnknownBound );
		}
		return Rounded;
	}

	// 画素の位置（倍精度）を、範囲の外でもあふれない整数にする（NaN は、とても小さい値）。
	int32 ToPixelIndex( float64 Value )
	{
		constexpr float64 Limit = 1073741824.0; // 2 の 30 乗。
		if ( !( Value > -Limit ) )
		{
			return -1073741824;
		}
		if ( Value > Limit )
		{
			return 1073741824;
		}
		return static_cast<int32>( Value );
	}

	// 向きつきの辺（両端のローカルの位置のビット列）のハッシュ。
	uint64 HashEdge( const float32* From, const float32* To )
	{
		uint64 Hash = 14695981039346656037ull;
		const float32* Ends[2] = { From, To };
		for ( const float32* End : Ends )
		{
			for ( int32 Axis = 0; Axis < 3; ++Axis )
			{
				Hash ^= __builtin_bit_cast( uint32, End[Axis] );
				Hash *= 1099511628211ull;
			}
		}
		Hash ^= Hash >> 29;
		Hash *= 0xBF58476D1CE4E5B9ull;
		Hash ^= Hash >> 32;
		return Hash;
	}

	// 2 つのローカルの位置が、ビット列まで同じか（同じなら、GPU も同じ画面の点にする）。
	bool IsSamePosition( const float32* A, const float32* B )
	{
		return __builtin_bit_cast( uint32, A[0] ) == __builtin_bit_cast( uint32, B[0] ) && __builtin_bit_cast( uint32, A[1] ) == __builtin_bit_cast( uint32, B[1] )
			&& __builtin_bit_cast( uint32, A[2] ) == __builtin_bit_cast( uint32, B[2] );
	}
}

void CGeometryOcclusionBuffer::Prepare( const void* InOwner, uint64 InVersion, int32 InWidth, int32 InHeight )
{
	if ( InWidth <= 0 || InHeight <= 0 || InWidth > MaxSize || InHeight > MaxSize )
	{
		InWidth = 0;
		InHeight = 0;
	}
	if ( InOwner != Owner || InVersion != Version || InWidth != Width || InHeight != Height )
	{
		Forget(); // いまの並びのまま、書いた升目を戻す（これで、どの升目も、覚えていない状態）。
	}
	if ( InWidth != Width || InHeight != Height )
	{
		Width = InWidth;
		Height = InHeight;
		CellsX = ( Width + CellSize - 1 ) / CellSize;
		CellsY = ( Height + CellSize - 1 ) / CellSize;
		if ( Cells.Num() < CellsX * CellsY )
		{
			Cells.SetNum( CellsX * CellsY ); // 足した升目も、覚えていない状態。前からの升目は、忘れたので、並びが替わってもそのまま使える。
		}
	}
	Owner = InOwner;
	Version = InVersion;
}

void CGeometryOcclusionBuffer::Forget()
{
	NumRecordedTriangles = 0;
	for ( int32 CellY = DirtyMinY; CellY <= DirtyMaxY; ++CellY )
	{
		FCell* Row = Cells.GetData() + CellY * CellsX;
		for ( int32 CellX = DirtyMinX; CellX <= DirtyMaxX; ++CellX )
		{
			Row[CellX] = FCell();
		}
	}
	DirtyMinX = TNumericLimits<int32>::Max();
	DirtyMinY = TNumericLimits<int32>::Max();
	DirtyMaxX = -1;
	DirtyMaxY = -1;
	bHasOccluders = false;
}

void CGeometryOcclusionBuffer::AddTriangles( const FOcclusionTransform& Transform, const FDrawVertex3D* Vertices, int32 NumVertices, const uint32* Indices, int32 NumIndices, int32 Alpha, EGeometryCulling Culling )
{
	if ( Width <= 0 || Vertices == nullptr || NumVertices <= 0 || Alpha <= 0 )
	{
		return;
	}
	const int32 NumCorners = Indices != nullptr ? NumIndices : NumVertices; // 三角形の角の数。
	if ( NumCorners < 3 || NumCorners % 3 != 0 || NumCorners / 3 > MaxTrianglesPerDraw )
	{
		return;
	}
	NumRecordedTriangles += NumCorners / 3; // 覚えられなかった三角形も、手間は数える。
	if ( Indices != nullptr )
	{
		for ( int32 Index = 0; Index < NumIndices; ++Index )
		{
			if ( Indices[Index] >= static_cast<uint32>( NumVertices ) )
			{
				return; // 範囲の外を指す添字があれば、描画そのものが正しくないので、何も覚えない。
			}
		}
	}
	Polygons.Reset();
	for ( int32 Corner = 0; Corner < NumCorners; Corner += 3 )
	{
		const FDrawVertex3D* Sources[3] = {};
		bool bOpaque = true; // どの頂点も、画素を捨てないアルファか。
		for ( int32 Offset = 0; Offset < 3; ++Offset )
		{
			Sources[Offset] = &Vertices[Indices != nullptr ? static_cast<int32>( Indices[Corner + Offset] ) : Corner + Offset];
			bOpaque = bOpaque && Sources[Offset]->Diffuse[3] * Alpha / 255 > 0;
		}
		if ( bOpaque )
		{
			AddTriangle( Transform, Sources, Culling );
		}
	}
	if ( Polygons.IsEmpty() )
	{
		return;
	}
	FindNeighbors();
	for ( int32 Index = 0; Index < Polygons.Num(); ++Index )
	{
		RasterizePolygon( Index );
	}
}

void CGeometryOcclusionBuffer::AddTriangle( const FOcclusionTransform& Transform, const FDrawVertex3D* const ( &Sources )[3], EGeometryCulling Culling )
{
	FClipVertex Corners[3];
	bool bInside = true; // どの角も、確かに近い面と遠い面の間（余白つき）にあり、GPU も切り取らないか。
	bool bBeforeNear = true; // どの角も、確かに近い面の手前か（GPU は 1 画素も塗らない）。
	bool bBeyondFar = true; // どの角も、確かに遠い面の向こうか。
	for ( int32 Corner = 0; Corner < 3; ++Corner )
	{
		FClipVertex& Vertex = Corners[Corner];
		if ( !TransformPoint( Transform, Sources[Corner]->Position, Vertex ) )
		{
			return;
		}
		const float64 Z = Vertex.Clip[2];
		const float64 W = Vertex.Clip[3];
		const float64 ErrorZ = Vertex.Error[2];
		const float64 ErrorW = Vertex.Error[3];
		bBeforeNear = bBeforeNear && Z + ErrorZ < 0.0;
		bBeyondFar = bBeyondFar && ( W - Z ) + ( ErrorW + ErrorZ ) < 0.0;
		const float64 LowW = W - ErrorW; // w の下限。
		if ( !( LowW > MinW ) )
		{
			bInside = false;
			continue;
		}
		const float64 LowDepth = ( Z - ErrorZ ) / ( Z - ErrorZ >= 0.0 ? W + ErrorW : LowW ); // GPU の深度（z / w）の下限。
		const float64 HighDepth = ( Z + ErrorZ ) / ( Z + ErrorZ >= 0.0 ? LowW : W + ErrorW ); // GPU の深度の上限。
		bInside = bInside && LowDepth > KeyedDepthMargin && HighDepth < 1.0 - KeyedDepthMargin;
	}
	if ( bBeforeNear || bBeyondFar )
	{
		return;
	}
	FScreenPolygon Polygon;
	if ( bInside )
	{
		for ( int32 Corner = 0; Corner < 3; ++Corner )
		{
			if ( !Project( Corners[Corner].Clip, Corners[Corner].Error, Polygon.Points[Corner] ) )
			{
				return;
			}
			Polygon.Keys[Corner] = Sources[Corner]->Position;
		}
		Polygon.NumPoints = 3;
	}
	else
	{
		FClipVertex Near[2 * MaxPolygonPoints + 2];
		const int32 NumNear = ClipPolygon( Corners, 3, Near, false );
		if ( NumNear < 3 || NumNear > MaxPolygonPoints )
		{
			return;
		}
		FClipVertex Far[2 * MaxPolygonPoints + 2];
		const int32 NumFar = ClipPolygon( Near, NumNear, Far, true );
		if ( NumFar < 3 || NumFar > MaxPolygonPoints )
		{
			return;
		}
		for ( int32 Index = 0; Index < NumFar; ++Index )
		{
			if ( !Project( Far[Index].Clip, Far[Index].Error, Polygon.Points[Index] ) )
			{
				return;
			}
		}
		Polygon.NumPoints = NumFar;
		Polygon.bClipped = true;
	}
	if ( !FinishPolygon( Polygon, Culling ) )
	{
		return;
	}
	if ( !Polygon.bClipped && !( Polygon.DepthRounding < 0.5 * KeyedDepthMargin ) )
	{
		// 補間の丸めが大きい（とても細い）三角形は、GPU が近い面・遠い面で切り取りうる。切り取った多角形と同じく、深度が確かに 0 〜 1 に収まる画素だけを覆い、辺を共有しない。
		Polygon.bClipped = true;
	}
	Polygons.Add( Polygon );
}

bool CGeometryOcclusionBuffer::Project( const float64 ( &Clip )[4], const float64 ( &Error )[4], FScreenPoint& Out ) const
{
	const float64 W = Clip[3];
	const float64 LowW = W - Error[3]; // w の下限。
	if ( !( LowW > MinW ) )
	{
		return false;
	}
	const float64 NormalizedX = Clip[0] / W;
	const float64 NormalizedY = Clip[1] / W;
	const float64 NormalizedZ = Clip[2] / W;
	// x / w の誤差: (x + dx) / (w + dw) - x / w = (dx - (x / w) * dw) / (w + dw)。
	const float64 ErrorX = ( Error[0] + NMath::Abs( NormalizedX ) * Error[3] ) / LowW;
	const float64 ErrorY = ( Error[1] + NMath::Abs( NormalizedY ) * Error[3] ) / LowW;
	const float64 ErrorZ = ( Error[2] + NMath::Abs( NormalizedZ ) * Error[3] ) / LowW;
	const float64 HalfWidth = 0.5 * static_cast<float64>( Width );
	const float64 HalfHeight = 0.5 * static_cast<float64>( Height );
	const float64 PixelErrorX = ErrorX * HalfWidth;
	const float64 PixelErrorY = ErrorY * HalfHeight;
	Out.X = ( NormalizedX + 1.0 ) * HalfWidth;
	Out.Y = ( 1.0 - NormalizedY ) * HalfHeight;
	Out.Z = NormalizedZ;
	// GPU の透視除算と、画素への変換の丸め（位置の大きさの割合）と、格子へ寄せる量も足す。
	Out.PositionError = NMath::Sqrt( PixelErrorX * PixelErrorX + PixelErrorY * PixelErrorY ) + GpuPixelError + 8.0 * RoundingUnit * ( NMath::Abs( Out.X ) + NMath::Abs( Out.Y ) );
	Out.DepthError = ErrorZ + 4.0 * RoundingUnit * NMath::Abs( NormalizedZ );
	return NMath::IsFinite( Out.X ) && NMath::IsFinite( Out.Y ) && NMath::IsFinite( Out.Z ) && NMath::IsFinite( Out.PositionError ) && NMath::IsFinite( Out.DepthError );
}

bool CGeometryOcclusionBuffer::FinishPolygon( FScreenPolygon& Polygon, EGeometryCulling Culling ) const
{
	const int32 Count = Polygon.NumPoints;
	const FScreenPoint& Origin = Polygon.Points[0];
	float64 Area2 = 0.0; // 符号つきの面積の 2 倍（画面は y が下向きなので、正なら画面上で時計回り = 表）。
	for ( int32 Index = 1; Index + 1 < Count; ++Index )
	{
		const FScreenPoint& A = Polygon.Points[Index];
		const FScreenPoint& B = Polygon.Points[Index + 1];
		Area2 += ( A.X - Origin.X ) * ( B.Y - Origin.Y ) - ( B.X - Origin.X ) * ( A.Y - Origin.Y );
	}
	if ( !NMath::IsFinite( Area2 ) || Area2 == 0.0 )
	{
		return false;
	}
	const bool bFront = Area2 > 0.0;
	if ( ( Culling == EGeometryCulling::BackFaces && !bFront ) || ( Culling == EGeometryCulling::FrontFaces && bFront ) )
	{
		return false;
	}
	if ( !bFront )
	{
		// 裏も描くときは、点の並びを逆にして、時計回りにそろえる（覆う画素は変わらない）。
		for ( int32 Low = 0, High = Count - 1; Low < High; ++Low, --High )
		{
			const FScreenPoint Swapped = Polygon.Points[Low];
			Polygon.Points[Low] = Polygon.Points[High];
			Polygon.Points[High] = Swapped;
		}
		if ( Count == 3 )
		{
			const float32* SwappedKey = Polygon.Keys[0];
			Polygon.Keys[0] = Polygon.Keys[2];
			Polygon.Keys[2] = SwappedKey;
		}
		Area2 = -Area2;
	}
	Polygon.Area2 = Area2;
	// 深度の平面（画面の x, y の 1 次式）: 面積がいちばん大きい 3 点で決める（細い組を避ける）。
	int32 Best[3] = { 0, 1, 2 };
	float64 BestArea = -1.0;
	for ( int32 First = 0; First < Count; ++First )
	{
		for ( int32 Second = First + 1; Second < Count; ++Second )
		{
			for ( int32 Third = Second + 1; Third < Count; ++Third )
			{
				const FScreenPoint& A = Polygon.Points[First];
				const FScreenPoint& B = Polygon.Points[Second];
				const FScreenPoint& C = Polygon.Points[Third];
				const float64 Area = NMath::Abs( ( B.X - A.X ) * ( C.Y - A.Y ) - ( C.X - A.X ) * ( B.Y - A.Y ) );
				if ( Area > BestArea )
				{
					BestArea = Area;
					Best[0] = First;
					Best[1] = Second;
					Best[2] = Third;
				}
			}
		}
	}
	const FScreenPoint& P0 = Polygon.Points[Best[0]];
	const FScreenPoint& P1 = Polygon.Points[Best[1]];
	const FScreenPoint& P2 = Polygon.Points[Best[2]];
	const float64 DX1 = P1.X - P0.X;
	const float64 DY1 = P1.Y - P0.Y;
	const float64 DZ1 = P1.Z - P0.Z;
	const float64 DX2 = P2.X - P0.X;
	const float64 DY2 = P2.Y - P0.Y;
	const float64 DZ2 = P2.Z - P0.Z;
	const float64 Determinant = DX1 * DY2 - DX2 * DY1;
	if ( !NMath::IsFinite( Determinant ) || Determinant == 0.0 )
	{
		return false;
	}
	Polygon.PlaneX = ( DZ1 * DY2 - DZ2 * DY1 ) / Determinant;
	Polygon.PlaneY = ( DX1 * DZ2 - DX2 * DZ1 ) / Determinant;
	Polygon.PlaneConstant = P0.Z - Polygon.PlaneX * P0.X - Polygon.PlaneY * P0.Y;
	Polygon.Gradient = NMath::Abs( Polygon.PlaneX ) + NMath::Abs( Polygon.PlaneY );
	// GPU の点 V' での、GPU の深度と平面の差: |z' - D(V')| <= 深度の誤差 + 傾き * 位置の誤差 + 平面からの外れ。GPU の深度は、多角形の上で、点の深度の凸結合なので、どこでもこの差に収まる。
	float64 PlaneMargin = 0.0;
	float64 PositionError = 0.0;
	float64 DepthCeiling = -TNumericLimits<float64>::Infinity();
	float64 LargestDepth = 0.0; // 深度の絶対値の最大（補間の丸めの目安）。
	Polygon.MinX = Polygon.MaxX = Origin.X;
	Polygon.MinY = Polygon.MaxY = Origin.Y;
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		const FScreenPoint& Point = Polygon.Points[Index];
		const float64 Fit = NMath::Abs( Point.Z - ( Polygon.PlaneX * Point.X + Polygon.PlaneY * Point.Y + Polygon.PlaneConstant ) );
		PlaneMargin = NMath::Max( PlaneMargin, Point.DepthError + Polygon.Gradient * Point.PositionError + Fit );
		PositionError = NMath::Max( PositionError, Point.PositionError );
		DepthCeiling = NMath::Max( DepthCeiling, Point.Z + Point.DepthError );
		LargestDepth = NMath::Max( LargestDepth, NMath::Abs( Point.Z ) );
		Polygon.MinX = NMath::Min( Polygon.MinX, Point.X );
		Polygon.MaxX = NMath::Max( Polygon.MaxX, Point.X );
		Polygon.MinY = NMath::Min( Polygon.MinY, Point.Y );
		Polygon.MaxY = NMath::Max( Polygon.MaxY, Point.Y );
	}
	const float64 SpanX = Polygon.MaxX - Polygon.MinX;
	const float64 SpanY = Polygon.MaxY - Polygon.MinY;
	const float64 Diameter = NMath::Sqrt( SpanX * SpanX + SpanY * SpanY ); // 多角形を包む箱の対角線（画素）。
	Polygon.PlaneMargin = PlaneMargin;
	Polygon.PositionError = PositionError;
	Polygon.DepthCeiling = DepthCeiling;
	// GPU は、深度を平面の式で補間する（項の大きさは、深度と、傾き * 広がり）。その float の丸めを、多めに見積もる。
	Polygon.DepthRounding = DepthRoundingBase + 16.0 * RoundingUnit * ( LargestDepth + Polygon.Gradient * Diameter );
	return NMath::IsFinite( Polygon.PlaneX ) && NMath::IsFinite( Polygon.PlaneY ) && NMath::IsFinite( Polygon.PlaneConstant ) && NMath::IsFinite( PlaneMargin )
		&& NMath::IsFinite( DepthCeiling ) && NMath::IsFinite( Polygon.DepthRounding );
}

void CGeometryOcclusionBuffer::FindNeighbors()
{
	int32 Capacity = 16;
	while ( Capacity < 6 * Polygons.Num() )
	{
		Capacity *= 2;
	}
	EdgeSlots.Reset();
	EdgeSlots.SetNum( Capacity );
	const uint64 SlotMask = static_cast<uint64>( Capacity - 1 );
	// 向きつきの辺を、表へ入れる（同じ向きの同じ辺がもう入っていれば、最初の三角形を残す）。
	for ( int32 PolygonIndex = 0; PolygonIndex < Polygons.Num(); ++PolygonIndex )
	{
		const FScreenPolygon& Polygon = Polygons[PolygonIndex];
		if ( Polygon.bClipped )
		{
			continue;
		}
		for ( int32 Edge = 0; Edge < 3; ++Edge )
		{
			const float32* From = Polygon.Keys[Edge];
			const float32* To = Polygon.Keys[( Edge + 1 ) % 3];
			const uint64 Hash = HashEdge( From, To );
			for ( uint64 Slot = Hash & SlotMask;; Slot = ( Slot + 1 ) & SlotMask )
			{
				FEdgeSlot& Entry = EdgeSlots[static_cast<int32>( Slot )];
				if ( Entry.Polygon < 0 )
				{
					Entry.Hash = Hash;
					Entry.Polygon = PolygonIndex;
					Entry.Edge = Edge;
					break;
				}
				const FScreenPolygon& Holder = Polygons[Entry.Polygon];
				if ( Entry.Hash == Hash && IsSamePosition( Holder.Keys[Entry.Edge], From ) && IsSamePosition( Holder.Keys[( Entry.Edge + 1 ) % 3], To ) )
				{
					break;
				}
			}
		}
	}
	// 逆の向きにたどる辺を探して、隣にする（その三角形は、辺の向こう側にある）。
	for ( int32 PolygonIndex = 0; PolygonIndex < Polygons.Num(); ++PolygonIndex )
	{
		FScreenPolygon& Polygon = Polygons[PolygonIndex];
		if ( Polygon.bClipped )
		{
			continue;
		}
		for ( int32 Edge = 0; Edge < 3; ++Edge )
		{
			const float32* From = Polygon.Keys[( Edge + 1 ) % 3];
			const float32* To = Polygon.Keys[Edge];
			const uint64 Hash = HashEdge( From, To );
			for ( uint64 Slot = Hash & SlotMask;; Slot = ( Slot + 1 ) & SlotMask )
			{
				const FEdgeSlot& Entry = EdgeSlots[static_cast<int32>( Slot )];
				if ( Entry.Polygon < 0 )
				{
					break;
				}
				const FScreenPolygon& Holder = Polygons[Entry.Polygon];
				if ( Entry.Hash == Hash && IsSamePosition( Holder.Keys[Entry.Edge], From ) && IsSamePosition( Holder.Keys[( Entry.Edge + 1 ) % 3], To ) )
				{
					if ( Entry.Polygon != PolygonIndex )
					{
						Polygon.Neighbors[Edge] = Entry.Polygon;
						Polygon.NeighborEdges[Edge] = Entry.Edge;
					}
					break;
				}
			}
		}
	}
}

void CGeometryOcclusionBuffer::RasterizePolygon( int32 Index )
{
	const FScreenPolygon& Polygon = Polygons[Index];
	if ( Polygon.MaxX < 0.0 || Polygon.MinX > static_cast<float64>( Width ) || Polygon.MaxY < 0.0 || Polygon.MinY > static_cast<float64>( Height ) )
	{
		return;
	}
	const int32 Count = Polygon.NumPoints;
	// 隣と合わせた誤差と余白（共有する辺の近くの画素は、GPU が隣の三角形で塗ることもあるので、隣の値も含める）。
	float64 Error = Polygon.PositionError;
	float64 PlaneMargin = Polygon.PlaneMargin;
	float64 NeighborGradient = 0.0;
	float64 Ceiling = Polygon.DepthCeiling;
	float64 Rounding = Polygon.DepthRounding;
	bool bShared[MaxPolygonPoints] = {};
	for ( int32 Edge = 0; Edge < Count; ++Edge )
	{
		const int32 Neighbor = Polygon.Neighbors[Edge];
		if ( Neighbor < 0 )
		{
			continue;
		}
		const FScreenPolygon& Other = Polygons[Neighbor];
		Error = NMath::Max( Error, Other.PositionError );
		PlaneMargin = NMath::Max( PlaneMargin, Other.PlaneMargin );
		NeighborGradient = NMath::Max( NeighborGradient, Other.Gradient );
		Ceiling = NMath::Max( Ceiling, Other.DepthCeiling );
		Rounding = NMath::Max( Rounding, Other.DepthRounding );
		bShared[Edge] = true;
	}
	const float64 Reach = Error + SharedEdgeTolerance; // 画素の中心が、隣のほかの辺から離れているべき距離。
	// 隣のほかの 2 辺は、共有する辺の両端から、隣の側へ出る。共有する辺から Reach 以内の帯の画素は、端から Reach / sin(隣の角) より離れていれば、その 2 辺からも Reach より離れる。
	// sin(隣の角) = 隣の面積の 2 倍 / (共有する辺の長さ * 端から隣の残りの点までの長さ)。
	FCornerDisk Disks[2 * MaxPolygonPoints];
	int32 NumDisks = 0;
	for ( int32 Edge = 0; Edge < Count; ++Edge )
	{
		if ( !bShared[Edge] )
		{
			continue;
		}
		const FScreenPolygon& Other = Polygons[Polygon.Neighbors[Edge]];
		const FScreenPoint& From = Polygon.Points[Edge];
		const FScreenPoint& To = Polygon.Points[( Edge + 1 ) % Count];
		const FScreenPoint& Apex = Other.Points[( Polygon.NeighborEdges[Edge] + 2 ) % 3];
		const float64 Length = NMath::Sqrt( ( To.X - From.X ) * ( To.X - From.X ) + ( To.Y - From.Y ) * ( To.Y - From.Y ) );
		const float64 FromApex = NMath::Sqrt( ( Apex.X - From.X ) * ( Apex.X - From.X ) + ( Apex.Y - From.Y ) * ( Apex.Y - From.Y ) );
		const float64 ToApex = NMath::Sqrt( ( Apex.X - To.X ) * ( Apex.X - To.X ) + ( Apex.Y - To.Y ) * ( Apex.Y - To.Y ) );
		const float64 RadiusFrom = Reach * Length * FromApex / Other.Area2;
		const float64 RadiusTo = Reach * Length * ToApex / Other.Area2;
		if ( !( RadiusFrom <= MaxCornerRadius && RadiusTo <= MaxCornerRadius ) )
		{
			bShared[Edge] = false; // 隣が細すぎる。共有しないとして、誤差の分だけ内側へ寄せる。
			continue;
		}
		Disks[NumDisks++] = { From.X, From.Y, RadiusFrom, Edge };
		Disks[NumDisks++] = { To.X, To.Y, RadiusTo, Edge };
	}
	const float64 DepthMargin = PlaneMargin + ( Polygon.Gradient + NeighborGradient ) * Error + Rounding; // 平面の値に足して、GPU の深度の上限にする量。
	Ceiling += Rounding;
	// 画素の中心が満たすべき半平面: 共有しない辺は、誤差の分だけ内側。共有する辺は、辺まで（丸めの分だけ外も含める）。
	FHalfPlane Lines[MaxPolygonPoints]; // 辺ごとの、正規化した直線（内側が正の距離）。
	FHalfPlane Planes[MaxPolygonPoints + 2];
	int32 NumPlanes = 0;
	for ( int32 Edge = 0; Edge < Count; ++Edge )
	{
		const FScreenPoint& From = Polygon.Points[Edge];
		const FScreenPoint& To = Polygon.Points[( Edge + 1 ) % Count];
		const float64 Length = NMath::Sqrt( ( To.X - From.X ) * ( To.X - From.X ) + ( To.Y - From.Y ) * ( To.Y - From.Y ) );
		if ( !( Length > 0.0 ) )
		{
			continue; // 切り取りで重なった点。ほかの辺が囲む。
		}
		FHalfPlane& Line = Lines[Edge];
		Line.A = -( To.Y - From.Y ) / Length;
		Line.B = ( To.X - From.X ) / Length;
		Line.C = -( Line.A * From.X + Line.B * From.Y );
		const float64 Margin = bShared[Edge] ? -SharedEdgeTolerance : Error + MarginEpsilon;
		Planes[NumPlanes++] = { Line.A, Line.B, Line.C - Margin };
	}
	if ( Polygon.bClipped )
	{
		// 近い面・遠い面で GPU が切り取る位置は、こちらと丸めの分ずれる。GPU の深度が確かに 0 〜 1 に収まる画素だけを覆う。
		const float64 Allowance = PlaneMargin + Rounding + InsideMargin;
		Planes[NumPlanes++] = { Polygon.PlaneX, Polygon.PlaneY, Polygon.PlaneConstant - Allowance };
		Planes[NumPlanes++] = { -Polygon.PlaneX, -Polygon.PlaneY, 1.0 - Polygon.PlaneConstant - Allowance };
	}
	const int32 RowBegin = NMath::Max( 0, ToPixelIndex( NMath::Ceil( Polygon.MinY - 0.5 ) ) );
	const int32 RowEnd = NMath::Min( Height - 1, ToPixelIndex( NMath::Floor( Polygon.MaxY - 0.5 ) ) );
	const int32 ColumnBegin = NMath::Max( 0, ToPixelIndex( NMath::Ceil( Polygon.MinX - 0.5 ) ) );
	const int32 ColumnEnd = NMath::Min( Width - 1, ToPixelIndex( NMath::Floor( Polygon.MaxX - 0.5 ) ) );
	if ( RowBegin > RowEnd || ColumnBegin > ColumnEnd )
	{
		return;
	}
	for ( int32 CellY = RowBegin / CellSize; CellY <= RowEnd / CellSize; ++CellY )
	{
		// 行ごとに、半平面をすべて満たす画素の範囲 [Left, Right] を求める。
		int32 Left[CellSize];
		int32 Right[CellSize];
		int32 SpanLeft = ColumnEnd + 1;
		int32 SpanRight = -1;
		const int32 Top = CellY * CellSize;
		for ( int32 Row = 0; Row < CellSize; ++Row )
		{
			Left[Row] = 0;
			Right[Row] = -1;
			const int32 Y = Top + Row;
			if ( Y < RowBegin || Y > RowEnd )
			{
				continue;
			}
			const float64 CenterY = static_cast<float64>( Y ) + 0.5;
			float64 Low = static_cast<float64>( ColumnBegin );
			float64 High = static_cast<float64>( ColumnEnd );
			for ( int32 PlaneIndex = 0; PlaneIndex < NumPlanes; ++PlaneIndex )
			{
				const FHalfPlane& Plane = Planes[PlaneIndex];
				const float64 Rest = Plane.B * CenterY + Plane.C; // A * (x + 0.5) + Rest >= 0 を満たす画素 x を求める。
				if ( Plane.A > 0.0 )
				{
					Low = NMath::Max( Low, NMath::Ceil( -Rest / Plane.A - 0.5 ) );
				}
				else if ( Plane.A < 0.0 )
				{
					High = NMath::Min( High, NMath::Floor( -Rest / Plane.A - 0.5 ) );
				}
				else if ( !( Rest >= 0.0 ) )
				{
					High = -1.0; // この行は、どの画素も満たさない。
				}
			}
			if ( !( Low <= High ) )
			{
				continue;
			}
			Left[Row] = static_cast<int32>( Low );
			Right[Row] = static_cast<int32>( High );
			SpanLeft = NMath::Min( SpanLeft, Left[Row] );
			SpanRight = NMath::Max( SpanRight, Right[Row] );
		}
		if ( SpanLeft > SpanRight )
		{
			continue;
		}
		for ( int32 CellX = SpanLeft / CellSize; CellX <= SpanRight / CellSize; ++CellX )
		{
			const int32 X0 = CellX * CellSize;
			uint64 Mask = 0;
			int32 BoxLeft = CellSize; // 覆う画素を包む箱（升目の中の位置）。
			int32 BoxRight = -1;
			int32 BoxTop = CellSize;
			int32 BoxBottom = -1;
			for ( int32 Row = 0; Row < CellSize; ++Row )
			{
				const int32 First = NMath::Max( Left[Row], X0 ) - X0;
				const int32 Last = NMath::Min( Right[Row], X0 + CellSize - 1 ) - X0;
				if ( First > Last )
				{
					continue;
				}
				const uint64 Bits = ( 0xFFull >> ( CellSize - 1 - ( Last - First ) ) ) << First;
				Mask |= Bits << ( Row * CellSize );
				BoxLeft = NMath::Min( BoxLeft, First );
				BoxRight = NMath::Max( BoxRight, Last );
				BoxTop = NMath::Min( BoxTop, Row );
				BoxBottom = NMath::Max( BoxBottom, Row );
			}
			// 共有する辺の端の円の中で、辺の近くにある画素は、覆わない。
			for ( int32 DiskIndex = 0; DiskIndex < NumDisks && Mask != 0; ++DiskIndex )
			{
				const FCornerDisk& Disk = Disks[DiskIndex];
				const FHalfPlane& Line = Lines[Disk.Edge];
				const int32 DiskLeft = NMath::Max( X0, ToPixelIndex( NMath::Ceil( Disk.X - Disk.Radius - 0.5 ) ) );
				const int32 DiskRight = NMath::Min( X0 + CellSize - 1, ToPixelIndex( NMath::Floor( Disk.X + Disk.Radius - 0.5 ) ) );
				const int32 DiskTop = NMath::Max( Top, ToPixelIndex( NMath::Ceil( Disk.Y - Disk.Radius - 0.5 ) ) );
				const int32 DiskBottom = NMath::Min( Top + CellSize - 1, ToPixelIndex( NMath::Floor( Disk.Y + Disk.Radius - 0.5 ) ) );
				for ( int32 Y = DiskTop; Y <= DiskBottom; ++Y )
				{
					for ( int32 X = DiskLeft; X <= DiskRight; ++X )
					{
						const uint64 Bit = 1ull << ( ( Y - Top ) * CellSize + ( X - X0 ) );
						const float64 CenterX = static_cast<float64>( X ) + 0.5;
						const float64 CenterY = static_cast<float64>( Y ) + 0.5;
						const float64 DeltaX = CenterX - Disk.X;
						const float64 DeltaY = CenterY - Disk.Y;
						const float64 Distance = Line.A * CenterX + Line.B * CenterY + Line.C; // 共有する辺からの距離（内側が正）。
						if ( ( Mask & Bit ) != 0 && Distance <= Reach && DeltaX * DeltaX + DeltaY * DeltaY <= Disk.Radius * Disk.Radius )
						{
							Mask &= ~Bit;
						}
					}
				}
			}
			if ( Mask == 0 )
			{
				continue;
			}
			// 平面は 1 次式なので、覆う画素を包む箱の角で最大になる。
			const float64 PeakX = static_cast<float64>( X0 + ( Polygon.PlaneX >= 0.0 ? BoxRight : BoxLeft ) ) + 0.5;
			const float64 PeakY = static_cast<float64>( Top + ( Polygon.PlaneY >= 0.0 ? BoxBottom : BoxTop ) ) + 0.5;
			const float64 Value = NMath::Min( Polygon.PlaneX * PeakX + Polygon.PlaneY * PeakY + Polygon.PlaneConstant + DepthMargin, Ceiling );
			if ( Value < 1.0 )
			{
				Merge( CellX, CellY, Mask, RoundUpToFloat32( Value ) );
			}
		}
	}
}

void CGeometryOcclusionBuffer::Merge( int32 CellX, int32 CellY, uint64 Mask, float32 Value )
{
	FCell& Cell = Cells[CellY * CellsX + CellX];
	if ( !( Value < Cell.Bound ) )
	{
		return; // どの画素の上限も下がらない。
	}
	if ( ( Cell.PartialMask & ~Mask ) == 0 )
	{
		// 前の一部の画素を、すべて覆う: 新しい値に置き換える（その画素は、新しい面が覆うので、新しい値も上限として正しい）。
		Cell.PartialMask = Mask;
		Cell.PartialBound = Value;
	}
	else
	{
		// 合わせる: 両方の画素に、大きいほうの値を使う（どちらの画素でも、上限として正しい）。
		Cell.PartialMask |= Mask;
		Cell.PartialBound = NMath::Max( Cell.PartialBound, Value );
	}
	const uint64 Pixels = GetCellPixels( CellX, CellY );
	if ( ( Cell.PartialMask & Pixels ) == Pixels )
	{
		// 全画素がそろった（PartialBound は Bound より小さい）。
		Cell.Bound = Cell.PartialBound;
		Cell.PartialMask = 0;
		Cell.PartialBound = UnknownBound;
	}
	DirtyMinX = NMath::Min( DirtyMinX, CellX );
	DirtyMinY = NMath::Min( DirtyMinY, CellY );
	DirtyMaxX = NMath::Max( DirtyMaxX, CellX );
	DirtyMaxY = NMath::Max( DirtyMaxY, CellY );
	bHasOccluders = true;
}

uint64 CGeometryOcclusionBuffer::GetCellPixels( int32 CellX, int32 CellY ) const
{
	const int32 Columns = NMath::Min( CellSize, Width - CellX * CellSize );
	const int32 Rows = NMath::Min( CellSize, Height - CellY * CellSize );
	const uint64 RowBits = 0xFFull >> ( CellSize - Columns );
	const uint64 Selected = Rows >= CellSize ? ~0ull : ( 1ull << ( Rows * CellSize ) ) - 1;
	return ( RowBits * 0x0101010101010101ull ) & Selected;
}

bool CGeometryOcclusionBuffer::IsHidden( const FOcclusionTransform& Transform, const FVector3& Min, const FVector3& Max, float64 ExpandPixels ) const
{
	if ( !bHasOccluders || Width <= 0 )
	{
		return false;
	}
	const float64 Low[3] = { NMath::Min( Min.x, Max.x ), NMath::Min( Min.y, Max.y ), NMath::Min( Min.z, Max.z ) };
	const float64 High[3] = { NMath::Max( Min.x, Max.x ), NMath::Max( Min.y, Max.y ), NMath::Max( Min.z, Max.z ) };
	// 箱の中のどの点でも、誤差の上限は、軸ごとの絶対値の最大で求めた値以下。
	float64 Error[4];
	for ( int32 Column = 0; Column < 4; ++Column )
	{
		Error[Column] = Transform.Error[3][Column];
		for ( int32 Axis = 0; Axis < 3; ++Axis )
		{
			Error[Column] += NMath::Max( NMath::Abs( Low[Axis] ), NMath::Abs( High[Axis] ) ) * Transform.Error[Axis][Column];
		}
	}
	// 箱の上で w は 1 次式、x / w・y / w・z / w は 1 次分数式なので、最小と最大は角にある。
	float64 LowestW = TNumericLimits<float64>::Infinity();
	float64 MinX = TNumericLimits<float64>::Infinity();
	float64 MaxX = -TNumericLimits<float64>::Infinity();
	float64 MinY = TNumericLimits<float64>::Infinity();
	float64 MaxY = -TNumericLimits<float64>::Infinity();
	float64 MinZ = TNumericLimits<float64>::Infinity();
	float64 MaxZ = -TNumericLimits<float64>::Infinity();
	for ( int32 Corner = 0; Corner < 8; ++Corner )
	{
		const float64 Point[3] = { ( Corner & 1 ) != 0 ? High[0] : Low[0], ( Corner & 2 ) != 0 ? High[1] : Low[1], ( Corner & 4 ) != 0 ? High[2] : Low[2] };
		float64 Clip[4];
		for ( int32 Column = 0; Column < 4; ++Column )
		{
			Clip[Column] = Point[0] * Transform.Clip[0][Column] + Point[1] * Transform.Clip[1][Column] + Point[2] * Transform.Clip[2][Column] + Transform.Clip[3][Column];
		}
		const float64 LowW = Clip[3] - Error[3];
		if ( !( LowW > MinW ) )
		{
			return false; // カメラの面に近すぎる・後ろにある角（または、値が有限でない）。
		}
		LowestW = NMath::Min( LowestW, LowW );
		MinX = NMath::Min( MinX, Clip[0] / Clip[3] );
		MaxX = NMath::Max( MaxX, Clip[0] / Clip[3] );
		MinY = NMath::Min( MinY, Clip[1] / Clip[3] );
		MaxY = NMath::Max( MaxY, Clip[1] / Clip[3] );
		MinZ = NMath::Min( MinZ, Clip[2] / Clip[3] );
		MaxZ = NMath::Max( MaxZ, Clip[2] / Clip[3] );
	}
	const float64 LargestX = NMath::Max( NMath::Abs( MinX ), NMath::Abs( MaxX ) );
	const float64 LargestY = NMath::Max( NMath::Abs( MinY ), NMath::Abs( MaxY ) );
	const float64 LargestZ = NMath::Max( NMath::Abs( MinZ ), NMath::Abs( MaxZ ) );
	const float64 ErrorX = ( Error[0] + LargestX * Error[3] ) / LowestW;
	const float64 ErrorY = ( Error[1] + LargestY * Error[3] ) / LowestW;
	const float64 ErrorZ = ( Error[2] + LargestZ * Error[3] ) / LowestW;
	const float64 Depth = MinZ - ErrorZ - 4.0 * RoundingUnit * LargestZ - OccludeeDepthRounding; // 物の画素の、GPU の深度の下限。
	if ( !( Depth > 0.0 ) )
	{
		return false;
	}
	const float64 HalfWidth = 0.5 * static_cast<float64>( Width );
	const float64 HalfHeight = 0.5 * static_cast<float64>( Height );
	const float64 Left = ( MinX + 1.0 ) * HalfWidth;
	const float64 Right = ( MaxX + 1.0 ) * HalfWidth;
	const float64 Top = ( 1.0 - MaxY ) * HalfHeight;
	const float64 Bottom = ( 1.0 - MinY ) * HalfHeight;
	const float64 ReachX = ErrorX * HalfWidth + GpuPixelError + 8.0 * RoundingUnit * NMath::Max( NMath::Abs( Left ), NMath::Abs( Right ) ) + ExpandPixels;
	const float64 ReachY = ErrorY * HalfHeight + GpuPixelError + 8.0 * RoundingUnit * NMath::Max( NMath::Abs( Top ), NMath::Abs( Bottom ) ) + ExpandPixels;
	const int32 ColumnBegin = NMath::Max( 0, ToPixelIndex( NMath::Ceil( Left - ReachX - 0.5 ) ) );
	const int32 ColumnEnd = NMath::Min( Width - 1, ToPixelIndex( NMath::Floor( Right + ReachX - 0.5 ) ) );
	const int32 RowBegin = NMath::Max( 0, ToPixelIndex( NMath::Ceil( Top - ReachY - 0.5 ) ) );
	const int32 RowEnd = NMath::Min( Height - 1, ToPixelIndex( NMath::Floor( Bottom + ReachY - 0.5 ) ) );
	if ( ColumnBegin > ColumnEnd || RowBegin > RowEnd )
	{
		return false; // 画面に画素の中心を持たない（視野の判定に任せる）。
	}
	for ( int32 CellY = RowBegin / CellSize; CellY <= RowEnd / CellSize; ++CellY )
	{
		const int32 CellTop = CellY * CellSize;
		const int32 FirstRow = NMath::Max( RowBegin, CellTop ) - CellTop;
		const int32 LastRow = NMath::Min( RowEnd, CellTop + CellSize - 1 ) - CellTop;
		const uint64 Rows = ( ~0ull >> ( CellSize * ( CellSize - 1 - LastRow ) ) ) & ( ~0ull << ( CellSize * FirstRow ) );
		const FCell* RowCells = Cells.GetData() + CellY * CellsX;
		for ( int32 CellX = ColumnBegin / CellSize; CellX <= ColumnEnd / CellSize; ++CellX )
		{
			const int32 CellLeft = CellX * CellSize;
			const int32 First = NMath::Max( ColumnBegin, CellLeft ) - CellLeft;
			const int32 Last = NMath::Min( ColumnEnd, CellLeft + CellSize - 1 ) - CellLeft;
			const uint64 Columns = ( 0xFFull >> ( CellSize - 1 - ( Last - First ) ) ) << First;
			const uint64 Area = ( Columns * 0x0101010101010101ull ) & Rows; // 物が重なりうる、この升目の画素。
			const FCell& Cell = RowCells[CellX];
			if ( ( Area & ~Cell.PartialMask ) != 0 && !( static_cast<float64>( Cell.Bound ) < Depth ) )
			{
				return false;
			}
			if ( ( Area & Cell.PartialMask ) != 0 && !( static_cast<float64>( Cell.PartialBound ) < Depth ) )
			{
				return false;
			}
		}
	}
	return true;
}

float64 CGeometryOcclusionBuffer::GetScreenArea( const FOcclusionTransform& Transform, const FVector3& Min, const FVector3& Max ) const
{
	const float64 ScreenWidth = static_cast<float64>( Width );
	const float64 ScreenHeight = static_cast<float64>( Height );
	float64 MinX = TNumericLimits<float64>::Infinity();
	float64 MaxX = -TNumericLimits<float64>::Infinity();
	float64 MinY = TNumericLimits<float64>::Infinity();
	float64 MaxY = -TNumericLimits<float64>::Infinity();
	for ( int32 Corner = 0; Corner < 8; ++Corner )
	{
		const float64 Point[3] = { ( Corner & 1 ) != 0 ? Max.x : Min.x, ( Corner & 2 ) != 0 ? Max.y : Min.y, ( Corner & 4 ) != 0 ? Max.z : Min.z };
		float64 Clip[4];
		for ( int32 Column = 0; Column < 4; ++Column )
		{
			Clip[Column] = Point[0] * Transform.Clip[0][Column] + Point[1] * Transform.Clip[1][Column] + Point[2] * Transform.Clip[2][Column] + Transform.Clip[3][Column];
		}
		if ( !NMath::IsFinite( Clip[0] ) || !NMath::IsFinite( Clip[1] ) || !NMath::IsFinite( Clip[3] ) )
		{
			return 0.0;
		}
		if ( !( Clip[3] > MinW ) )
		{
			return ScreenWidth * ScreenHeight; // カメラの面をまたぐ（近い）物は、画面で大きい。
		}
		MinX = NMath::Min( MinX, Clip[0] / Clip[3] );
		MaxX = NMath::Max( MaxX, Clip[0] / Clip[3] );
		MinY = NMath::Min( MinY, Clip[1] / Clip[3] );
		MaxY = NMath::Max( MaxY, Clip[1] / Clip[3] );
	}
	const float64 Left = NMath::Max( 0.0, ( MinX + 1.0 ) * 0.5 * ScreenWidth );
	const float64 Right = NMath::Min( ScreenWidth, ( MaxX + 1.0 ) * 0.5 * ScreenWidth );
	const float64 Top = NMath::Max( 0.0, ( 1.0 - MaxY ) * 0.5 * ScreenHeight );
	const float64 Bottom = NMath::Min( ScreenHeight, ( 1.0 - MinY ) * 0.5 * ScreenHeight );
	if ( !( Left < Right ) || !( Top < Bottom ) )
	{
		return 0.0;
	}
	return ( Right - Left ) * ( Bottom - Top );
}

float32 CGeometryOcclusionBuffer::GetPixelBound( int32 X, int32 Y ) const
{
	if ( X < 0 || Y < 0 || X >= Width || Y >= Height )
	{
		return UnknownBound;
	}
	const FCell& Cell = Cells[( Y / CellSize ) * CellsX + X / CellSize];
	const uint64 Bit = 1ull << ( ( Y % CellSize ) * CellSize + X % CellSize );
	return ( Cell.PartialMask & Bit ) != 0 ? NMath::Min( Cell.Bound, Cell.PartialBound ) : Cell.Bound;
}
