// SPDX-License-Identifier: MIT
#include "CanvasAntiAliasRules.h"
#include "Library/Math/MathUtils.h"

namespace NCanvasAntiAliasRules
{
	FFrameBand GetCurveFrameBand( float32 Thickness )
	{
		FFrameBand Band; // 返す帯。
		const float32 Visible = NMath::Max( Thickness, 1.0f ); // 太さ 1 より細くても、1 として描く。
		Band.Width = NMath::Max( Visible, 1.2f );
		Band.Inset = ( Band.Width - Visible ) * 0.5f;
		return Band;
	}

	int32 GetSegments( float32 Radius, int32 Requested )
	{
		if ( Requested > 0 )
		{
			return NMath::Clamp( Requested, 3, 512 );
		}
		if ( !( Radius > 0.25f ) )
		{
			return 12;
		}
		const float32 HalfAngle = NMath::Acos( 1.0f - 0.25f / Radius ); // 1 辺が張る中心角の半分。
		const int32 Count = HalfAngle > 0.0f ? static_cast<int32>( NMath::Min( NMath::Ceil( NMath::PI / HalfAngle ), 1024.0f ) ) : 256; // たわみが 0.25 画素以下になる辺の数。
		return NMath::Clamp( ( Count + 3 ) / 4 * 4, 12, 256 );
	}

	float32 GetEdgeWidth( float32 Width, int32 Segments )
	{
		return Segments >= 3 ? Width * NMath::Cos( NMath::PI / Segments ) : Width;
	}

	FFrameBand GetPolygonFrameBand( float32 Thickness )
	{
		FFrameBand Band; // 返す帯。
		if ( Thickness <= 1.0f )
		{
			Band.Inset = 0.5f;
			Band.Width = 1.0f;
		}
		else if ( Thickness < 2.5f )
		{
			Band.Inset = 0;
			Band.Width = Thickness;
		}
		else
		{
			const float32 Outer = ( Thickness - 1.0f ) * 0.5f; // 辺から外へ。
			const float32 Inner = Thickness * 0.5f - 0.19f; // 辺から内へ。
			Band.Inset = ( Inner - Outer ) * 0.5f;
			Band.Width = Inner + Outer;
		}
		return Band;
	}

	FFrameBand GetRoundBoxFrameBand( float32 Thickness )
	{
		FFrameBand Band; // 返す帯。
		if ( Thickness <= 1.0f )
		{
			Band.Inset = 0.625f;
			Band.Width = 1.25f;
		}
		else
		{
			Band.Inset = 0;
			Band.Width = Thickness;
		}
		return Band;
	}

	bool GetLineSegment( float32 X0, float32 Y0, float32 X1, float32 Y1, float32 ( &Result )[4] )
	{
		const float32 X = X1 - X0, Y = Y1 - Y0; // 始点から終点への向き。
		const float32 Length = NMath::Sqrt( X * X + Y * Y ); // 向きの長さ。
		if ( !( Length > 0 ) || !NMath::IsFinite( Length ) )
		{
			return false;
		}
		const float32 Trim = NMath::Min( 0.5f, Length * 0.5f ); // 終点側を縮める量（短い線は、つぶさない）。
		Result[0] = X0 + PointShift;
		Result[1] = Y0 + PointShift;
		Result[2] = X1 + PointShift - X / Length * Trim;
		Result[3] = Y1 + PointShift - Y / Length * Trim;
		return true;
	}

	bool InsetPolygon( const float32* Points, int32 Count, float32 Inset, float32* Result )
	{
		if ( !Points || !Result || Count < 3 || Count > 512 )
		{
			return false;
		}
		float32 Area = 0; // 向きから、内側を決める。
		for ( int32 Index = 0; Index < Count; ++Index )
		{
			const int32 Next = ( Index + 1 ) % Count; // 閉じた点列の次の点。
			Area += Points[Index * 2] * Points[Next * 2 + 1] - Points[Next * 2] * Points[Index * 2 + 1];
		}
		if ( !NMath::IsFinite( Area ) || NMath::Abs( Area ) < 0.00001f )
		{
			return false;
		}
		for ( int32 Index = 0; Index < Count; ++Index )
		{
			const int32 Previous = ( Index + Count - 1 ) % Count, Next = ( Index + 1 ) % Count; // 頂点へ入る辺と出る辺。
			float32 X0 = Points[Index * 2] - Points[Previous * 2], Y0 = Points[Index * 2 + 1] - Points[Previous * 2 + 1]; // 入る辺。
			float32 X1 = Points[Next * 2] - Points[Index * 2], Y1 = Points[Next * 2 + 1] - Points[Index * 2 + 1]; // 出る辺。
			const float32 Length0 = NMath::Sqrt( X0 * X0 + Y0 * Y0 ), Length1 = NMath::Sqrt( X1 * X1 + Y1 * Y1 ); // 向きの正規化用。
			if ( Length0 < 0.00001f || Length1 < 0.00001f )
			{
				return false;
			}
			X0 /= Length0;
			Y0 /= Length0;
			X1 /= Length1;
			Y1 /= Length1;
			// 描画先が輪郭の帯を作るときと同じ、頂点の外向き方向（鋭角で、過大な頂点を作らない）。
			const float32 Factor = ( Area > 0 ? 1.0f : -1.0f ) / NMath::Max( 0.25f, 1 + X0 * X1 + Y0 * Y1 );
			Result[Index * 2] = Points[Index * 2] - ( Y0 + Y1 ) * Factor * Inset;
			Result[Index * 2 + 1] = Points[Index * 2 + 1] + ( X0 + X1 ) * Factor * Inset;
		}
		float32 NewArea = 0; // 動かした後の向きと大きさ。
		for ( int32 Index = 0; Index < Count; ++Index )
		{
			const int32 Next = ( Index + 1 ) % Count; // 閉じた点列の次の点。
			NewArea += Result[Index * 2] * Result[Next * 2 + 1] - Result[Next * 2] * Result[Index * 2 + 1];
		}
		if ( !NMath::IsFinite( NewArea ) || NewArea * Area <= 0 || ( Inset > 0 && NMath::Abs( NewArea ) >= NMath::Abs( Area ) ) )
		{
			return false;
		}
		for ( int32 Index = 0; Index < Count; ++Index )
		{
			const int32 Next = ( Index + 1 ) % Count; // 閉じた点列の次の点。
			const float32 Along = ( Points[Next * 2] - Points[Index * 2] ) * ( Result[Next * 2] - Result[Index * 2] ) + ( Points[Next * 2 + 1] - Points[Index * 2 + 1] ) * ( Result[Next * 2 + 1] - Result[Index * 2 + 1] ); // 辺の向きが、元と同じなら正（内側へ動かしすぎて、裏返っていないか）。
			if ( !( Along > 0 ) )
			{
				return false;
			}
		}
		return true;
	}
}
