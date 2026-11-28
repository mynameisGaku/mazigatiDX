// SPDX-License-Identifier: MIT
#include "CanvasPixelShapes.h"
#include "Library/Core/Collection/Array.h"
#include "Library/Math/MathUtils.h"

namespace
{
	constexpr float32 LineBandThickness = 1.4f; // DxLib の太さ 1 の線と、三角形・四角形の枠は、幅 1.4 画素の帯と画素まで一致する（実測）。
	constexpr int32 MaxExtent = 2048; // これより大きい円・楕円・角丸は、一般の経路で描く（矩形の数を抑える）。

	// 凸な図形の、1 行ぶんの区間（両端を含む）。Left > Right は、その行に画素が無いこと。
	struct FRowSpan
	{
		int32 Left = 0;
		int32 Right = -1;

		bool IsEmpty() const
		{
			return Left > Right;
		}
	};

	// 縦に続く同じ区間を 1 つにまとめた矩形（Bottom は含まない）。
	struct FRun
	{
		int32 Left = 0;
		int32 Right = 0;
		int32 Top = 0;
		int32 Bottom = 0;
	};

	// Y の行の区間 [Left, Right] を足す。直前の行と同じ区間なら、その矩形を 1 行伸ばす。
	void AddRun( TArray<FRun>& Runs, int32 Left, int32 Right, int32 Y )
	{
		for ( int32 Index = Runs.Num() - 1; Index >= 0 && Runs[Index].Bottom >= Y; --Index )
		{
			if ( Runs[Index].Bottom == Y && Runs[Index].Left == Left && Runs[Index].Right == Right )
			{
				++Runs[Index].Bottom;
				return;
			}
		}
		FRun Run;
		Run.Left = Left;
		Run.Right = Right;
		Run.Top = Y;
		Run.Bottom = Y + 1;
		Runs.Add( Run );
	}

	void DrawRuns( IRenderCanvas2D& Canvas, const TArray<FRun>& Runs, FColor32 Color )
	{
		for ( const FRun& Run : Runs )
		{
			Canvas.Box( static_cast<float32>( Run.Left ), static_cast<float32>( Run.Top ), static_cast<float32>( Run.Right + 1 ), static_cast<float32>( Run.Bottom ), Color, true, 1.0f );
		}
	}

	// 塗りつぶし: 行ごとの区間を、矩形にして描く。
	void FillRows( IRenderCanvas2D& Canvas, int32 Top, const TArray<FRowSpan>& Rows, FColor32 Color )
	{
		TArray<FRun> Runs;
		for ( int32 Index = 0; Index < Rows.Num(); ++Index )
		{
			if ( !Rows[Index].IsEmpty() )
			{
				AddRun( Runs, Rows[Index].Left, Rows[Index].Right, Top + Index );
			}
		}
		DrawRuns( Canvas, Runs, Color );
	}

	// 枠: 塗りつぶした形の、4 近傍のどれかが形の外にある画素（太さ 1 の枠）。DxLib の円・楕円・角丸の枠は、これと一致する（実測）。
	void FrameRows( IRenderCanvas2D& Canvas, int32 Top, const TArray<FRowSpan>& Rows, FColor32 Color )
	{
		TArray<FRun> Runs;
		const FRowSpan Outside; // 形の外（空の区間）。
		for ( int32 Index = 0; Index < Rows.Num(); ++Index )
		{
			const FRowSpan& Row = Rows[Index];
			if ( Row.IsEmpty() )
			{
				continue;
			}
			const FRowSpan& Above = Index > 0 ? Rows[Index - 1] : Outside;
			const FRowSpan& Below = Index + 1 < Rows.Num() ? Rows[Index + 1] : Outside;
			if ( Above.IsEmpty() || Below.IsEmpty() )
			{
				AddRun( Runs, Row.Left, Row.Right, Top + Index ); // 上か下が外なら、行の全体が境界。
				continue;
			}
			const int32 InnerLeft = NMath::Max( Row.Left + 1, NMath::Max( Above.Left, Below.Left ) ); // 上下の行にも左右の画素がある、内側。
			const int32 InnerRight = NMath::Min( Row.Right - 1, NMath::Min( Above.Right, Below.Right ) );
			if ( InnerLeft > InnerRight )
			{
				AddRun( Runs, Row.Left, Row.Right, Top + Index );
			}
			else
			{
				AddRun( Runs, Row.Left, InnerLeft - 1, Top + Index );
				AddRun( Runs, InnerRight + 1, Row.Right, Top + Index );
			}
		}
		DrawRuns( Canvas, Runs, Color );
	}

	// 円の行ごとの区間: 中点円アルゴリズム（判定値の初期値は 1 - r）。DxLib の円と、半径 0〜20 の 10 通りで全画素一致した（実測。「中心から半径 + 0.5 以内」などの式では、一致しない半径が出る）。
	void MakeCircleRows( int32 X, int32 Radius, TArray<FRowSpan>& Rows )
	{
		TArray<int32> Half; // 行ごとの、中心から右端までの距離（行は、中心の行からの距離 + Radius）。
		Half.SetNum( Radius * 2 + 1 );
		for ( int32 Index = 0; Index < Half.Num(); ++Index )
		{
			Half[Index] = -1;
		}
		int32 Across = 0, Down = Radius, Decision = 1 - Radius; // 八分円を、上から斜め 45 度まで進める。
		while ( Across <= Down )
		{
			Half[Radius + Down] = NMath::Max( Half[Radius + Down], Across );
			Half[Radius - Down] = NMath::Max( Half[Radius - Down], Across );
			Half[Radius + Across] = NMath::Max( Half[Radius + Across], Down ); // 対称（縦と横を入れ替えた点）。
			Half[Radius - Across] = NMath::Max( Half[Radius - Across], Down );
			++Across;
			if ( Decision < 0 )
			{
				Decision += 2 * Across + 1;
			}
			else
			{
				--Down;
				Decision += 2 * ( Across - Down ) + 1;
			}
		}
		for ( int32 Index = 0; Index < Half.Num(); ++Index )
		{
			FRowSpan Span;
			Span.Left = X - Half[Index];
			Span.Right = X + Half[Index];
			Rows.Add( Span );
		}
	}

	// 楕円の行ごとの区間。DxLib の式そのものは分からず、半軸 + 0.25（横）・+ 0.5（縦）の楕円が、測った 6 つの形で最も近い（画素の 1% が違う）。
	void MakeOvalRows( int32 X, int32 Rx, int32 Ry, TArray<FRowSpan>& Rows )
	{
		const float64 AxisY = static_cast<float64>( Ry ) + 0.5;
		const float64 AxisX = static_cast<float64>( Rx ) + 0.25;
		for ( int32 Row = -Ry; Row <= Ry; ++Row )
		{
			FRowSpan Span;
			const float64 Ratio = static_cast<float64>( Row ) / AxisY;
			const float64 Remain = 1.0 - Ratio * Ratio;
			if ( Remain >= 0.0 )
			{
				const int32 Half = static_cast<int32>( NMath::Floor( AxisX * NMath::Sqrt( Remain ) ) );
				Span.Left = X - Half;
				Span.Right = X + Half;
			}
			Rows.Add( Span );
		}
	}

	// 角丸の四角形の行ごとの区間: 四隅の楕円（中心は角から丸みの半径 + 0.5 内側、半軸は丸みの半径 + 0.25）の内側と、四隅の間の矩形（DxLib の塗りと 3 つの形で 0〜4 画素の差。実測）。
	void MakeRoundBoxRows( int32 X0, int32 Y0, int32 X1, int32 Y1, float64 Rx, float64 Ry, TArray<FRowSpan>& Rows )
	{
		const float64 Left = static_cast<float64>( X0 ), Right = static_cast<float64>( X1 ), Top = static_cast<float64>( Y0 ), Bottom = static_cast<float64>( Y1 );
		const float64 CenterLeft = Left + Rx + 0.5, CenterRight = Right - Rx - 0.5; // 左右の丸みの中心。
		for ( int32 Y = Y0; Y < Y1; ++Y )
		{
			const float64 PixelY = static_cast<float64>( Y ) + 0.5;
			float64 SpanLeft = Left, SpanRight = Right; // 丸みの行でなければ、行の全体（画素の中心の範囲）。
			if ( PixelY < Top + Ry || PixelY > Bottom - Ry )
			{
				SpanLeft = Left + Rx; // 丸みの行は、四隅の間の矩形から始めて、四隅の楕円の内側を足す。
				SpanRight = Right - Rx;
				const float64 CenterY = PixelY < Top + Ry ? Top + Ry + 0.5 : Bottom - Ry - 0.5; // 上下の丸みの中心。
				const float64 Ratio = ( PixelY - CenterY ) / ( Ry + 0.25 );
				const float64 Remain = 1.0 - Ratio * Ratio;
				if ( Remain >= 0.0 )
				{
					const float64 Half = ( Rx + 0.25 ) * NMath::Sqrt( Remain );
					SpanLeft = NMath::Min( CenterLeft - Half, SpanLeft );
					SpanRight = NMath::Max( CenterRight + Half, SpanRight );
				}
			}
			FRowSpan Span;
			Span.Left = NMath::Max( X0, static_cast<int32>( NMath::Ceil( SpanLeft - 0.5 ) ) ); // 画素の中心が区間に入る、最も左と右の画素。
			Span.Right = NMath::Min( X1 - 1, static_cast<int32>( NMath::Floor( SpanRight - 0.5 ) ) );
			Rows.Add( Span );
		}
	}
}

CCanvasPixelShapes::CCanvasPixelShapes( IRenderCanvas2D& InCanvas )
	: Canvas( InCanvas )
{
}

bool CCanvasPixelShapes::DrawLine( int32 X0, int32 Y0, int32 X1, int32 Y1, FColor32 Color, int32 Thickness ) const
{
	if ( Thickness < 1 )
	{
		return false;
	}
	if ( X0 == X1 && Y0 == Y1 )
	{
		return true; // 長さ 0 の線は、何も描かない（DxLib も、一般の経路も同じ）。
	}
	const int32 Below = Thickness / 2; // 画素に揃えた帯が、線の行（列）より前へ出る数。
	if ( Y0 == Y1 )
	{
		// 横線: 行は [Y - Thickness / 2, + Thickness)。太さ 1 は、始点から終点の手前まで（逆向きなら、始点の次から終点まで）。太さ 2 以上は、小さい側から大きい側の手前まで。
		const int32 Start = Thickness == 1 && X1 < X0 ? X1 + 1 : NMath::Min( X0, X1 );
		const int32 End = Thickness == 1 && X1 < X0 ? X0 + 1 : NMath::Max( X0, X1 );
		Canvas.Box( static_cast<float32>( Start ), static_cast<float32>( Y0 - Below ), static_cast<float32>( End ), static_cast<float32>( Y0 - Below + Thickness ), Color, true, 1.0f );
		return true;
	}
	if ( X0 == X1 )
	{
		const int32 Start = Thickness == 1 && Y1 < Y0 ? Y1 + 1 : NMath::Min( Y0, Y1 );
		const int32 End = Thickness == 1 && Y1 < Y0 ? Y0 + 1 : NMath::Max( Y0, Y1 );
		Canvas.Box( static_cast<float32>( X0 - Below ), static_cast<float32>( Start ), static_cast<float32>( X0 - Below + Thickness ), static_cast<float32>( End ), Color, true, 1.0f );
		return true;
	}
	if ( Thickness != 1 )
	{
		return false; // 太い斜めの線は、一般の経路で（DxLib の太さ 2 以上の斜めの線は、画素まで一致している）。
	}
	// 太さ 1 の斜めの線: 端点は画素の中心（+ 0.5）、終点側を半画素縮めた、幅 1.4 の帯。
	const float64 DeltaX = static_cast<float64>( X1 - X0 ), DeltaY = static_cast<float64>( Y1 - Y0 );
	const float64 Length = NMath::Sqrt( DeltaX * DeltaX + DeltaY * DeltaY );
	const float32 EndX = static_cast<float32>( static_cast<float64>( X1 ) + 0.5 - DeltaX / Length * 0.5 );
	const float32 EndY = static_cast<float32>( static_cast<float64>( Y1 ) + 0.5 - DeltaY / Length * 0.5 );
	Canvas.Line( static_cast<float32>( X0 ) + 0.5f, static_cast<float32>( Y0 ) + 0.5f, EndX, EndY, Color, LineBandThickness );
	return true;
}

bool CCanvasPixelShapes::DrawCircle( int32 X, int32 Y, int32 Radius, FColor32 Color, bool bFill, int32 Thickness ) const
{
	if ( Radius < 0 || Radius > MaxExtent || ( !bFill && Thickness != 1 ) )
	{
		return false; // 太い枠は、一般の経路で。
	}
	TArray<FRowSpan> Rows;
	MakeCircleRows( X, Radius, Rows );
	if ( bFill )
	{
		FillRows( Canvas, Y - Radius, Rows, Color );
	}
	else
	{
		FrameRows( Canvas, Y - Radius, Rows, Color );
	}
	return true;
}

bool CCanvasPixelShapes::DrawOval( int32 X, int32 Y, int32 Rx, int32 Ry, FColor32 Color, bool bFill, int32 Thickness ) const
{
	if ( Rx < 1 || Ry < 1 || Rx > MaxExtent || Ry > MaxExtent || ( !bFill && Thickness != 1 ) )
	{
		return false;
	}
	TArray<FRowSpan> Rows;
	MakeOvalRows( X, Rx, Ry, Rows );
	if ( bFill )
	{
		FillRows( Canvas, Y - Ry, Rows, Color );
	}
	else
	{
		FrameRows( Canvas, Y - Ry, Rows, Color );
	}
	return true;
}

bool CCanvasPixelShapes::DrawRoundBox( int32 X0, int32 Y0, int32 X1, int32 Y1, int32 Rx, int32 Ry, FColor32 Color, bool bFill ) const
{
	const int32 Left = NMath::Min( X0, X1 ), Right = NMath::Max( X0, X1 ), Top = NMath::Min( Y0, Y1 ), Bottom = NMath::Max( Y0, Y1 ); // 向きをそろえた四辺。
	if ( Right - Left < 2 || Bottom - Top < 2 || Right - Left > 2 * MaxExtent || Bottom - Top > 2 * MaxExtent )
	{
		return false;
	}
	const float64 RadiusX = NMath::Min( static_cast<float64>( Rx ), 0.5 * static_cast<float64>( Right - Left ) ); // 丸みは、辺の半分まで。
	const float64 RadiusY = NMath::Min( static_cast<float64>( Ry ), 0.5 * static_cast<float64>( Bottom - Top ) );
	if ( RadiusX <= 0.0 || RadiusY <= 0.0 )
	{
		return false; // 丸みなしは、一般の経路で。
	}
	TArray<FRowSpan> Rows;
	MakeRoundBoxRows( Left, Top, Right, Bottom, RadiusX, RadiusY, Rows );
	if ( bFill )
	{
		FillRows( Canvas, Top, Rows, Color );
	}
	else
	{
		FrameRows( Canvas, Top, Rows, Color );
	}
	return true;
}

bool CCanvasPixelShapes::DrawPolygonFrame( const int32* Points, int32 Count, FColor32 Color ) const
{
	if ( !Points || Count < 3 || Count > 4 )
	{
		return false;
	}
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		const int32 Next = ( Index + 1 ) % Count;
		Canvas.Line( static_cast<float32>( Points[Index * 2] ), static_cast<float32>( Points[Index * 2 + 1] ), static_cast<float32>( Points[Next * 2] ), static_cast<float32>( Points[Next * 2 + 1] ), Color, LineBandThickness );
	}
	return true;
}
