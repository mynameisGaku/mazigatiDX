// SPDX-License-Identifier: MIT
#include "EffectEditorCurveGraph.h"

#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Math/MathUtils.h"

namespace
{
	constexpr float32 GrabRadius = 8.0f; // 点をつかめる距離（ピクセル）。
	constexpr float32 PointRadius = 4.5f;
	constexpr float32 Margin = 7.0f;     // 端の点や線が枠で欠けないように空ける幅（ピクセル）。
	constexpr ImU32 BackColor = IM_COL32( 24, 25, 30, 255 );
	constexpr ImU32 GridColor = IM_COL32( 255, 255, 255, 22 );
	constexpr ImU32 FrameColor = IM_COL32( 255, 255, 255, 60 );
	constexpr ImU32 LineColor = IM_COL32( 240, 190, 90, 255 );
	constexpr ImU32 PointColor = IM_COL32( 235, 238, 245, 255 );
	constexpr ImU32 ActiveColor = IM_COL32( 120, 170, 255, 255 );

	// 1 フレームの、グラフの上の操作
	struct FGraphInput
	{
		ImVec2 Origin;
		ImVec2 Size;
		ImVec2 Target;                   // 動かす点の行き先。足すときは、足す位置（画面の座標）。
		int32 HoveredKey = INDEX_NONE;
		int32 DraggedKey = INDEX_NONE;   // 動かしている点。
		int32 RemovedKey = INDEX_NONE;
		bool bMoved = false;             // このフレームに、動かしている点を Target へ移すか。
		bool bAdd = false;
		bool bEnded = false;             // ドラッグを終えたか。
		bool bShowHint = false;
	};

	// 寿命の位置と、画面の横の位置の変換
	float32 TimeToX( const ImVec2& Origin, const ImVec2& Size, float32 Time )
	{
		return Origin.x + Margin + ( Size.x - Margin * 2.0f ) * Time;
	}

	float32 XToTime( const ImVec2& Origin, const ImVec2& Size, float32 X )
	{
		return NMath::Clamp( ( X - Origin.x - Margin ) / ( Size.x - Margin * 2.0f ), 0.0f, 1.0f );
	}

	// ドラッグの間だけ覚えておく値の場所。曲線ごとの ID の下に作る
	ImGuiID GetDragKeyId() { return ImGui::GetID( "DragKey" ); }

	void BeginKeyDrag( int32 Index, const ImVec2& GrabOffset )
	{
		ImGuiStorage* const Storage = ImGui::GetStateStorage();
		Storage->SetInt( GetDragKeyId(), Index );
		Storage->SetFloat( ImGui::GetID( "GrabX" ), GrabOffset.x );
		Storage->SetFloat( ImGui::GetID( "GrabY" ), GrabOffset.y );
	}

	bool IsDraggingKey()
	{
		return ImGui::GetStateStorage()->GetInt( GetDragKeyId(), INDEX_NONE ) != INDEX_NONE;
	}

	// 点の位置（画面の座標）から、つかむ・動かす・足す・消すを読み取る。bEditable でなければ、触れない
	FGraphInput ReadGraphInput( const ImVec2& Origin, const ImVec2& Size, const TArray<ImVec2>& Points, bool bEditable )
	{
		FGraphInput Input;
		Input.Origin = Origin;
		Input.Size = Size;
		ImGui::InvisibleButton( "##CurveGraph", Size );
		const ImVec2 Mouse = ImGui::GetIO().MousePos;
		const bool bHovered = ImGui::IsItemHovered();
		ImGuiStorage* const Storage = ImGui::GetStateStorage();
		int32 DragKey = Storage->GetInt( GetDragKeyId(), INDEX_NONE );
		// ドラッグの途中で曲線が入れ替わったら（元に戻すなど）、つかんでいた点を放す
		if ( DragKey != INDEX_NONE && ( !ImGui::IsItemActive() || !Points.IsValidIndex( DragKey ) || !bEditable ) )
		{
			Storage->SetInt( GetDragKeyId(), INDEX_NONE );
			DragKey = INDEX_NONE;
			Input.bEnded = true;
		}
		if ( !bEditable )
		{
			return Input;
		}
		if ( bHovered && DragKey == INDEX_NONE )
		{
			float32 Nearest = GrabRadius * GrabRadius;
			for ( int32 Index = 0; Index < Points.Num(); ++Index )
			{
				const float32 X = Points[Index].x - Mouse.x;
				const float32 Y = Points[Index].y - Mouse.y;
				if ( X * X + Y * Y <= Nearest )
				{
					Nearest = X * X + Y * Y;
					Input.HoveredKey = Index;
				}
			}
			if ( ImGui::IsItemActivated() && Input.HoveredKey != INDEX_NONE )
			{
				// つかんだ瞬間に点がマウスの位置へ跳ばないように、ずれを覚える
				DragKey = Input.HoveredKey;
				BeginKeyDrag( DragKey, ImVec2( Points[DragKey].x - Mouse.x, Points[DragKey].y - Mouse.y ) );
			}
			else if ( Input.HoveredKey != INDEX_NONE && ImGui::IsMouseClicked( ImGuiMouseButton_Right ) )
			{
				Input.RemovedKey = Input.HoveredKey;
			}
			else if ( Input.HoveredKey == INDEX_NONE && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
			{
				Input.bAdd = true;
				Input.Target = Mouse;
			}
		}
		if ( DragKey != INDEX_NONE )
		{
			const ImVec2 Delta = ImGui::GetIO().MouseDelta;
			Input.DraggedKey = DragKey;
			Input.HoveredKey = DragKey;
			Input.bMoved = Delta.x != 0.0f || Delta.y != 0.0f;
			Input.Target = ImVec2( Mouse.x + Storage->GetFloat( ImGui::GetID( "GrabX" ) ), Mouse.y + Storage->GetFloat( ImGui::GetID( "GrabY" ) ) );
		}
		Input.bShowHint = DragKey == INDEX_NONE && ImGui::IsItemHovered( ImGuiHoveredFlags_ForTooltip );
		return Input;
	}

	// 数値の欄で読みやすいように、細かすぎる端数を落とす
	float32 RoundFine( float32 Value )
	{
		return NMath::Round( Value * 1000.0f ) / 1000.0f;
	}

	// 画面の横の位置を、隣のキーと重ならない時刻にする。Index のキーを Previous と Next の間に置けなければ false
	template<typename TCurve>
	bool FindKeyTime( const TCurve& Curve, int32 Previous, int32 Next, const FGraphInput& Input, float32& OutTime )
	{
		const float32 Earliest = Curve.Keys.IsValidIndex( Previous ) ? NMath::NextAfter( Curve.Keys[Previous].Time, 1.0f ) : 0.0f;
		const float32 Latest = Curve.Keys.IsValidIndex( Next ) ? NMath::NextAfter( Curve.Keys[Next].Time, 0.0f ) : 1.0f;
		if ( !( Earliest <= Latest ) )
		{
			return false;
		}
		OutTime = NMath::Clamp( RoundFine( XToTime( Input.Origin, Input.Size, Input.Target.x ) ), Earliest, Latest );
		return true;
	}

	// 時刻順を保って足せる位置を探し、キーを足してそのままドラッグを始める。足せなければ INDEX_NONE
	template<typename TCurve>
	int32 AddKeyAtTarget( TCurve& Curve, const FGraphInput& Input )
	{
		if ( Curve.Keys.Num() >= TCurve::MaxKeys )
		{
			return INDEX_NONE;
		}
		const float32 Wanted = XToTime( Input.Origin, Input.Size, Input.Target.x );
		int32 Index = 0;
		while ( Index < Curve.Keys.Num() && Curve.Keys[Index].Time < Wanted )
		{
			++Index;
		}
		typename TCurve::FKey Key;
		if ( !FindKeyTime( Curve, Index - 1, Index, Input, Key.Time ) )
		{
			return INDEX_NONE;
		}
		Curve.Keys.Insert( Key, Index );
		BeginKeyDrag( Index, ImVec2( 0.0f, 0.0f ) );
		return Index;
	}

	// 縦の目盛りの上端。すべてのキーが収まる、切りのよい値を選ぶ
	float32 FindViewTop( const FEffectScalarCurve& Curve, float32 DefaultValue, float32 Maximum )
	{
		float32 Highest = DefaultValue;
		for ( const FEffectScalarCurve::FKey& Key : Curve.Keys )
		{
			if ( NMath::IsFinite( Key.Value ) )
			{
				Highest = NMath::Max( Highest, Key.Value );
			}
		}
		float32 Top = 1.0f;
		while ( Top <= Highest && Top < Maximum )
		{
			Top *= 2.0f;
		}
		return NMath::Min( Top, Maximum );
	}

	void DrawPoint( ImDrawList& DrawList, const ImVec2& Position, bool bActive )
	{
		DrawList.AddCircleFilled( Position, bActive ? PointRadius + 1.5f : PointRadius, bActive ? ActiveColor : PointColor );
		DrawList.AddCircle( Position, bActive ? PointRadius + 1.5f : PointRadius, IM_COL32( 0, 0, 0, 200 ) );
	}
}

bool NEffectEditorUI::DrawScalarCurveGraph( FEffectScalarCurve& Curve, float32 DefaultValue, float32 Minimum, float32 Maximum, bool& bInputEnded )
{
	const ImVec2 Origin = ImGui::GetCursorScreenPos();
	const ImVec2 Size( NMath::Max( 64.0f, ImGui::GetContentRegionAvail().x ), 110.0f );
	const bool bEditable = Curve.Validate().IsEmpty();
	// ドラッグの間は目盛りを変えない。上へはみ出したぶんは、放したあとの目盛りに収まる
	ImGuiStorage* const Storage = ImGui::GetStateStorage();
	const ImGuiID ViewTopId = ImGui::GetID( "ViewTop" );
	float32 ViewTop = IsDraggingKey() ? Storage->GetFloat( ViewTopId, Maximum ) : FindViewTop( Curve, DefaultValue, Maximum );
	ViewTop = NMath::Max( ViewTop, Minimum + 0.001f );
	Storage->SetFloat( ViewTopId, ViewTop );
	const float32 PlotHeight = Size.y - Margin * 2.0f;
	const auto ToY = [&]( float32 Value ) { return Origin.y + Size.y - Margin - PlotHeight * NMath::Clamp( ( Value - Minimum ) / ( ViewTop - Minimum ), 0.0f, 1.0f ); };
	const auto ToValue = [&]( float32 Y ) { return NMath::Clamp( RoundFine( Minimum + ( Origin.y + Size.y - Margin - Y ) / PlotHeight * ( ViewTop - Minimum ) ), Minimum, Maximum ); };
	const auto ToPoint = [&]( const FEffectScalarCurve::FKey& Key ) { return ImVec2( TimeToX( Origin, Size, Key.Time ), ToY( Key.Value ) ); };

	TArray<ImVec2> Points;
	if ( bEditable )
	{
		for ( const FEffectScalarCurve::FKey& Key : Curve.Keys )
		{
			Points.Add( ToPoint( Key ) );
		}
	}
	const FGraphInput Input = ReadGraphInput( Origin, Size, Points, bEditable );
	bool bChanged = false;
	bInputEnded = Input.bEnded || bInputEnded;
	int32 ActiveKey = Input.HoveredKey;
	if ( Input.bMoved )
	{
		FEffectScalarCurve::FKey& Key = Curve.Keys[Input.DraggedKey];
		const FEffectScalarCurve::FKey Before = Key;
		FindKeyTime( Curve, Input.DraggedKey - 1, Input.DraggedKey + 1, Input, Key.Time );
		Key.Value = ToValue( Input.Target.y );
		bChanged = Key.Time != Before.Time || Key.Value != Before.Value;
	}
	else if ( Input.bAdd )
	{
		const int32 Added = AddKeyAtTarget( Curve, Input );
		if ( Added != INDEX_NONE )
		{
			Curve.Keys[Added].Value = ToValue( Input.Target.y );
			ActiveKey = Added;
			bChanged = true;
			bInputEnded = true;
		}
	}
	else if ( Input.RemovedKey != INDEX_NONE )
	{
		Curve.Keys.RemoveAt( Input.RemovedKey );
		ActiveKey = INDEX_NONE;
		bChanged = true;
		bInputEnded = true;
	}

	ImDrawList& DrawList = *ImGui::GetWindowDrawList();
	const ImVec2 End( Origin.x + Size.x, Origin.y + Size.y );
	DrawList.PushClipRect( Origin, End, true );
	DrawList.AddRectFilled( Origin, End, BackColor );
	for ( int32 Index = 0; Index <= 4; ++Index )
	{
		const float32 Ratio = static_cast<float32>( Index ) / 4.0f;
		const float32 Y = ToY( Minimum + ( ViewTop - Minimum ) * Ratio );
		DrawList.AddLine( ImVec2( Origin.x, Y ), ImVec2( End.x, Y ), GridColor );
		DrawList.AddLine( ImVec2( TimeToX( Origin, Size, Ratio ), Origin.y ), ImVec2( TimeToX( Origin, Size, Ratio ), End.y ), GridColor );
	}
	// 段階の補間も縦の線に見えるように、細かく区切ってつなぐ
	const int32 Steps = NMath::Clamp( static_cast<int32>( Size.x / 2.0f ), 16, 512 );
	ImVec2 Last;
	for ( int32 Index = 0; Index <= Steps; ++Index )
	{
		const float32 Time = static_cast<float32>( Index ) / static_cast<float32>( Steps );
		const ImVec2 Position( TimeToX( Origin, Size, Time ), ToY( Curve.Evaluate( Time, DefaultValue ) ) );
		if ( Index > 0 )
		{
			DrawList.AddLine( Last, Position, Curve.Keys.IsEmpty() ? FrameColor : LineColor, 2.0f );
		}
		Last = Position;
	}
	const FString TopLabel = FString::Printf( "%.3g", ViewTop );
	const FString BottomLabel = FString::Printf( "%.3g", Minimum );
	DrawList.AddText( ImVec2( Origin.x + 4.0f, Origin.y + 2.0f ), IM_COL32( 200, 205, 215, 160 ), *TopLabel );
	DrawList.AddText( ImVec2( Origin.x + 4.0f, End.y - ImGui::GetTextLineHeight() - 2.0f ), IM_COL32( 200, 205, 215, 160 ), *BottomLabel );
	if ( bEditable )
	{
		for ( int32 Index = 0; Index < Curve.Keys.Num(); ++Index )
		{
			DrawPoint( DrawList, ToPoint( Curve.Keys[Index] ), Index == ActiveKey );
		}
	}
	DrawList.AddRect( Origin, End, FrameColor );
	DrawList.PopClipRect();

	if ( Curve.Keys.IsValidIndex( ActiveKey ) && ( IsDraggingKey() || Input.bShowHint ) )
	{
		const FEffectScalarCurve::FKey& Key = Curve.Keys[ActiveKey];
		ImGui::SetTooltip( IsDraggingKey() ? NEditorCulture::Text( "時刻 %.3f　値 %.3f", "Time %.3f  Value %.3f" ) : NEditorCulture::Text( "時刻 %.3f　値 %.3f\nドラッグで動かす・右クリックで削除", "Time %.3f  Value %.3f\nDrag to move, right-click to delete" ), Key.Time, Key.Value );
	}
	else if ( Input.bShowHint )
	{
		ImGui::SetTooltip( "%s", NEditorCulture::Text( "ダブルクリックで点を追加", "Double-click to add a point" ) );
	}
	return bChanged;
}

bool NEffectEditorUI::DrawColorCurveGraph( FEffectColorCurve& Curve, bool& bInputEnded )
{
	const ImVec2 Origin = ImGui::GetCursorScreenPos();
	constexpr float32 BarHeight = 22.0f;
	const ImVec2 Size( NMath::Max( 64.0f, ImGui::GetContentRegionAvail().x ), BarHeight + 18.0f );
	const float32 PointY = Origin.y + BarHeight + 9.0f; // 点は、色を隠さないように帯の下へ並べる。
	const bool bEditable = Curve.Validate().IsEmpty();
	TArray<ImVec2> Points;
	if ( bEditable )
	{
		for ( const FEffectColorCurve::FKey& Key : Curve.Keys )
		{
			Points.Add( ImVec2( TimeToX( Origin, Size, Key.Time ), PointY ) );
		}
	}
	const FGraphInput Input = ReadGraphInput( Origin, Size, Points, bEditable );
	bool bChanged = false;
	bInputEnded = Input.bEnded || bInputEnded;
	int32 ActiveKey = Input.HoveredKey;
	if ( Input.bMoved )
	{
		FEffectColorCurve::FKey& Key = Curve.Keys[Input.DraggedKey];
		const float32 Before = Key.Time;
		FindKeyTime( Curve, Input.DraggedKey - 1, Input.DraggedKey + 1, Input, Key.Time );
		bChanged = Key.Time != Before;
	}
	else if ( Input.bAdd )
	{
		// 足しただけでは見た目が変わらないように、いまの曲線の色を使う
		const FEffectColorCurve Original = Curve;
		const int32 Added = AddKeyAtTarget( Curve, Input );
		if ( Added != INDEX_NONE )
		{
			Curve.Keys[Added].Value = Original.Evaluate( Curve.Keys[Added].Time, FColor::White );
			ActiveKey = Added;
			bChanged = true;
			bInputEnded = true;
		}
	}
	else if ( Input.RemovedKey != INDEX_NONE )
	{
		Curve.Keys.RemoveAt( Input.RemovedKey );
		ActiveKey = INDEX_NONE;
		bChanged = true;
		bInputEnded = true;
	}

	ImDrawList& DrawList = *ImGui::GetWindowDrawList();
	const ImVec2 BarStart( TimeToX( Origin, Size, 0.0f ), Origin.y );
	const ImVec2 BarEnd( TimeToX( Origin, Size, 1.0f ), Origin.y + BarHeight );
	const auto ToPacked = [&]( float32 Time )
	{
		const FColor Color = Curve.Evaluate( Time, FColor::White );
		return ImGui::ColorConvertFloat4ToU32( ImVec4( NMath::Clamp( Color.r, 0.0f, 1.0f ), NMath::Clamp( Color.g, 0.0f, 1.0f ), NMath::Clamp( Color.b, 0.0f, 1.0f ), NMath::Clamp( Color.a, 0.0f, 1.0f ) ) );
	};
	DrawList.AddRectFilled( BarStart, BarEnd, IM_COL32( 110, 110, 110, 255 ) ); // 透明な所は、この灰色が見える。
	constexpr int32 NumSegments = 64;
	for ( int32 Index = 0; Index < NumSegments; ++Index )
	{
		const float32 T0 = static_cast<float32>( Index ) / static_cast<float32>( NumSegments );
		const float32 T1 = static_cast<float32>( Index + 1 ) / static_cast<float32>( NumSegments );
		const ImU32 Left = ToPacked( T0 );
		const ImU32 Right = ToPacked( T1 );
		DrawList.AddRectFilledMultiColor( ImVec2( TimeToX( Origin, Size, T0 ), Origin.y ), ImVec2( TimeToX( Origin, Size, T1 ), BarEnd.y ), Left, Right, Right, Left );
	}
	DrawList.AddRect( BarStart, BarEnd, FrameColor );
	if ( bEditable )
	{
		for ( int32 Index = 0; Index < Curve.Keys.Num(); ++Index )
		{
			const float32 X = TimeToX( Origin, Size, Curve.Keys[Index].Time );
			DrawList.AddLine( ImVec2( X, Origin.y ), ImVec2( X, PointY ), Index == ActiveKey ? ActiveColor : IM_COL32( 0, 0, 0, 160 ) );
			DrawPoint( DrawList, ImVec2( X, PointY ), Index == ActiveKey );
		}
	}

	if ( Curve.Keys.IsValidIndex( ActiveKey ) && ( IsDraggingKey() || Input.bShowHint ) )
	{
		ImGui::SetTooltip( IsDraggingKey() ? NEditorCulture::Text( "時刻 %.3f", "Time %.3f" ) : NEditorCulture::Text( "時刻 %.3f\nドラッグで動かす・右クリックで削除", "Time %.3f\nDrag to move, right-click to delete" ), Curve.Keys[ActiveKey].Time );
	}
	else if ( Input.bShowHint )
	{
		ImGui::SetTooltip( "%s", NEditorCulture::Text( "ダブルクリックで点を追加", "Double-click to add a point" ) );
	}
	return bChanged;
}
