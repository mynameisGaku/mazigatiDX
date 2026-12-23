// SPDX-License-Identifier: MIT
#include "EffectEditorInternal.h"

#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Common/EditorCulture.h"

//=============================================================================
// プレビューの下に並べる時間の帯。
//   目盛りをドラッグすると、その時刻の姿で止まる。帯のドラッグで開始の遅れ、印のドラッグでバーストの時刻を変える。
//=============================================================================
namespace
{
	using EDragPart = FEffectEditorState::ETimelinePart;

	constexpr float32 RulerHeight = 20.0f;
	constexpr float32 RowHeight = 20.0f;
	constexpr int32 MaxVisibleRows = 5; // これより多いエミッターは、帯の中でスクロールする。
	constexpr float32 EndMargin = 8.0f; // 最後の時刻の印が切れないように、右端へ空ける幅。
	constexpr float32 BurstGrabRadius = 6.0f;

	// 時刻と画面の横の位置の対応
	struct FTimeScale
	{
		float32 Left = 0.0f;
		float32 PixelsPerSecond = 1.0f;

		float32 ToX( float32 Time ) const { return Left + Time * PixelsPerSecond; }
		float32 ToTime( float32 X ) const { return ( X - Left ) / PixelsPerSecond; }
	};

	float32 SafeTime( float32 Value )
	{
		return NMath::IsFinite( Value ) ? NMath::Clamp( Value, 0.0f, 10000.0f ) : 0.0f;
	}

	float32 RoundTime( float32 Value )
	{
		return NMath::Round( Value * 100.0f ) / 100.0f;
	}

	// 最後のバーストの時刻（エフェクトの始まりから数える）
	float32 GetLastBurstTime( const FParticleEmitterDefinition& Emitter )
	{
		return SafeTime( Emitter.Delay ) + ( Emitter.Bursts.IsEmpty() ? 0.0f : SafeTime( Emitter.Bursts.Last().Time ) );
	}

	bool IsLooping( const FParticleEffectDefinition& Definition )
	{
		return Definition.bLoop && SafeTime( Definition.Duration ) > 0.0f;
	}

	// 帯の上での、いまの時刻。繰り返すエフェクトは、いまの周の中の時刻
	float32 GetShownTime( const FEffectEditorState& S, float32 Length )
	{
		const FParticleEffectDefinition& Definition = S.Document.Get();
		return IsLooping( Definition ) ? NMath::Fmod( S.PreviewElapsed, Definition.Duration ) : NMath::Min( S.PreviewElapsed, Length );
	}

	void SeekPreview( FEffectEditorState& S, float32 Time )
	{
		const FParticleEffectDefinition& Definition = S.Document.Get();
		float32 Goal = NMath::Max( Time, 0.0f );
		if ( IsLooping( Definition ) )
		{
			// 前の周の粒子が残っている姿を保つため、過ぎた周の数は変えない
			Goal = NMath::Floor( S.PreviewElapsed / Definition.Duration ) * Definition.Duration + NMath::Min( Goal, Definition.Duration * 0.999f );
		}
		S.PreviewElapsed = Goal;
		S.FinishedTime = 0.0f;
		S.bPlaying = false;
		S.Playback.Reset(); // 終わった再生からも、時刻を保って作り直す。
		S.bPreviewRebuildPending = true;
	}

	void DrawRuler( FEffectEditorState& S, const FTimeScale& Scale, float32 Length, float32 ShownTime, float32 NameWidth, float32 Width )
	{
		const ImVec2 Origin = ImGui::GetCursorScreenPos();
		ImDrawList& DrawList = *ImGui::GetWindowDrawList();
		DrawList.AddRectFilled( ImVec2( Origin.x + NameWidth, Origin.y ), ImVec2( Origin.x + Width, Origin.y + RulerHeight ), IM_COL32( 36, 38, 46, 255 ) );
		// 数字が重ならない、切りのよい間隔を選ぶ
		float32 Interval = 0.1f;
		for ( int32 Step = 0; Interval * Scale.PixelsPerSecond < 52.0f; ++Step )
		{
			Interval *= Step % 3 == 1 ? 2.5f : 2.0f; // 0.1, 0.2, 0.5, 1, 2, 5, ...
		}
		for ( int32 Index = 0; Interval * Index <= Length + 0.0001f; ++Index )
		{
			const float32 X = Scale.ToX( Interval * Index );
			DrawList.AddLine( ImVec2( X, Origin.y + RulerHeight - 6.0f ), ImVec2( X, Origin.y + RulerHeight ), IM_COL32( 255, 255, 255, 90 ) );
			const FString Label = FString::Printf( "%.3g", Interval * Index );
			if ( X + 3.0f + ImGui::CalcTextSize( *Label ).x < Origin.x + Width )
			{
				DrawList.AddText( ImVec2( X + 3.0f, Origin.y + 1.0f ), IM_COL32( 190, 195, 205, 220 ), *Label );
			}
		}
		const FString TimeLabel = FString::Printf( NEditorCulture::Text( "%.2f 秒", "%.2f s" ), S.PreviewElapsed > Length && !IsLooping( S.Document.Get() ) ? S.PreviewElapsed : ShownTime );
		DrawList.AddText( ImVec2( Origin.x + 4.0f, Origin.y + 2.0f ), ImGui::GetColorU32( ImGuiCol_Text ), *TimeLabel );

		ImGui::SetCursorScreenPos( ImVec2( Origin.x + NameWidth, Origin.y ) );
		ImGui::InvisibleButton( "##Ruler", ImVec2( Width - NameWidth, RulerHeight ) );
		if ( ImGui::IsItemActivated() )
		{
			S.TimelinePart = EDragPart::Seek;
			S.TimelineLength = Length;
		}
		if ( ImGui::IsItemActive() && S.TimelinePart == EDragPart::Seek )
		{
			const float32 Time = NMath::Clamp( Scale.ToTime( ImGui::GetIO().MousePos.x ), 0.0f, Length );
			if ( ImGui::IsItemActivated() || ImGui::GetIO().MouseDelta.x != 0.0f )
			{
				SeekPreview( S, Time );
			}
		}
		else
		{
			ImGui::SetItemTooltip( "%s", NEditorCulture::Text( "クリックかドラッグで、その時刻の姿を止めて見る", "Click or drag to pause at that time" ) );
		}
		ImGui::SetCursorScreenPos( ImVec2( Origin.x, Origin.y + RulerHeight ) );
	}

	// つかんだ部分をマウスに合わせて動かし、文書へ反映する
	void ApplyRowDrag( FEffectEditorState& S, int32 Index, const FTimeScale& Scale )
	{
		FParticleEmitterDefinition Emitter = S.Document.Get().Emitters[Index];
		const float32 Time = RoundTime( Scale.ToTime( ImGui::GetIO().MousePos.x ) + S.TimelineGrabOffset );
		if ( S.TimelinePart == EDragPart::Delay )
		{
			Emitter.Delay = NMath::Clamp( Time, 0.0f, S.TimelineLength );
		}
		else if ( S.TimelinePart == EDragPart::Burst && Emitter.Bursts.IsValidIndex( S.TimelineBurst ) )
		{
			// 並び順が入れ替わると別のバーストをつかむことになるので、前後のバーストの間で止める
			const int32 Burst = S.TimelineBurst;
			const float32 Earliest = Burst > 0 ? SafeTime( Emitter.Bursts[Burst - 1].Time ) : 0.0f;
			const float32 Latest = Burst + 1 < Emitter.Bursts.Num() ? SafeTime( Emitter.Bursts[Burst + 1].Time ) : NMath::Max( S.TimelineLength - SafeTime( Emitter.Delay ), Earliest );
			Emitter.Bursts[Burst].Time = NMath::Clamp( Time, Earliest, NMath::Max( Earliest, Latest ) );
		}
		else
		{
			return;
		}
		NParticleEdit::SetEmitter( S.Document, Index, Emitter, "emitter-timeline" );
	}

	void DrawEmitterRow( FEffectEditorState& S, int32 Index, const FTimeScale& Scale, float32 Length, float32 NameWidth, float32 Width )
	{
		const ImVec2 Origin = ImGui::GetCursorScreenPos();
		const float32 CenterY = Origin.y + RowHeight * 0.5f;
		const ImVec2 Mouse = ImGui::GetIO().MousePos;
		ImGui::InvisibleButton( "##Row", ImVec2( Width, RowHeight ) );
		const bool bHovered = ImGui::IsItemHovered();
		const bool bActive = ImGui::IsItemActive();
		const bool bActivated = ImGui::IsItemActivated();

		// 帯の範囲と、マウスの下にある部分を調べる
		const FParticleEmitterDefinition* Emitter = &S.Document.Get().Emitters[Index];
		const float32 EffectEnd = SafeTime( S.Document.Get().Duration ) > 0.0f ? SafeTime( S.Document.Get().Duration ) : Length; // 発生が続く終わり。
		int32 HoveredBurst = INDEX_NONE;
		if ( bHovered && !( bActive && !bActivated ) )
		{
			float32 Nearest = BurstGrabRadius;
			for ( int32 Burst = 0; Burst < Emitter->Bursts.Num(); ++Burst )
			{
				const float32 Distance = NMath::Abs( Scale.ToX( SafeTime( Emitter->Delay ) + SafeTime( Emitter->Bursts[Burst].Time ) ) - Mouse.x );
				if ( Distance <= Nearest )
				{
					Nearest = Distance;
					HoveredBurst = Burst;
				}
			}
		}
		const auto GetEmitEnd = [&]() { return Emitter->Rate > 0.0f ? NMath::Max( EffectEnd, SafeTime( Emitter->Delay ) ) : NMath::Min( GetLastBurstTime( *Emitter ), EffectEnd ); };
		const auto GetBarEnd = [&]() { return NMath::Min( GetEmitEnd() + SafeTime( Emitter->Lifetime.Max ), Length ); };
		const bool bOverBar = bHovered && Mouse.x >= Scale.ToX( SafeTime( Emitter->Delay ) ) && Mouse.x <= NMath::Max( Scale.ToX( GetBarEnd() ), Scale.ToX( SafeTime( Emitter->Delay ) ) + 8.0f );
		if ( bActivated )
		{
			S.Document.EndEditSession();
			S.SelectedEmitter = Index;
			S.TimelineLength = Length;
			S.TimelineBurst = HoveredBurst;
			S.TimelinePart = HoveredBurst != INDEX_NONE ? EDragPart::Burst : bOverBar ? EDragPart::Delay : EDragPart::None;
			// つかんだ瞬間に値が跳ばないように、マウスとのずれを覚える
			const float32 Current = HoveredBurst != INDEX_NONE ? Emitter->Bursts[HoveredBurst].Time : Emitter->Delay;
			S.TimelineGrabOffset = SafeTime( Current ) - Scale.ToTime( Mouse.x );
		}
		else if ( bActive && ImGui::GetIO().MouseDelta.x != 0.0f )
		{
			ApplyRowDrag( S, Index, Scale );
			Emitter = &S.Document.Get().Emitters[Index]; // 編集で配列が作り直されたあとの内容を描く。
		}
		if ( ImGui::IsItemDeactivated() )
		{
			S.TimelinePart = EDragPart::None;
			S.Document.EndEditSession();
		}

		const bool bVisible = NEffectEditorUI::IsEmitterVisible( S, Index );
		const bool bSelected = S.SelectedEmitter == Index;
		const int32 Alpha = bVisible ? 255 : 90;
		const float32 Delay = SafeTime( Emitter->Delay );
		ImDrawList& DrawList = *ImGui::GetWindowDrawList();
		if ( bSelected )
		{
			DrawList.AddRectFilled( Origin, ImVec2( Origin.x + Width, Origin.y + RowHeight ), IM_COL32( 80, 120, 190, 50 ) );
		}
		const FString Name = FString::Printf( "%d  %s", Index + 1, *Emitter->Name );
		DrawList.PushClipRect( Origin, ImVec2( Origin.x + NameWidth - BurstGrabRadius, Origin.y + RowHeight ), true );
		DrawList.AddText( ImVec2( Origin.x + 4.0f, Origin.y + 2.0f ), ImGui::GetColorU32( bVisible ? ImGuiCol_Text : ImGuiCol_TextDisabled ), UI_TEXT( Name ) );
		DrawList.PopClipRect();
		DrawList.PushClipRect( ImVec2( Origin.x + NameWidth - BurstGrabRadius, Origin.y ), ImVec2( Origin.x + Width, Origin.y + RowHeight ), true );
		// 発生している間を濃く、最後の粒子が消えるまでを薄く描く
		const ImVec2 BarStart( Scale.ToX( Delay ), Origin.y + 4.0f );
		const float32 BarBottom = Origin.y + RowHeight - 4.0f;
		DrawList.AddRectFilled( BarStart, ImVec2( NMath::Max( Scale.ToX( GetBarEnd() ), BarStart.x + 3.0f ), BarBottom ), IM_COL32( 90, 130, 200, Alpha * 2 / 5 ), 2.0f );
		DrawList.AddRectFilled( BarStart, ImVec2( NMath::Max( Scale.ToX( NMath::Min( GetEmitEnd(), Length ) ), BarStart.x + 3.0f ), BarBottom ), IM_COL32( 90, 130, 200, Alpha * 4 / 5 ), 2.0f );
		for ( int32 Burst = 0; Burst < Emitter->Bursts.Num(); ++Burst )
		{
			const float32 Time = Delay + SafeTime( Emitter->Bursts[Burst].Time );
			const float32 X = Scale.ToX( Time );
			const bool bEmphasized = Burst == HoveredBurst || ( bActive && S.TimelinePart == EDragPart::Burst && S.TimelineBurst == Burst );
			// エフェクトの長さを過ぎたバーストは出ないので、薄くする
			const ImU32 Color = bEmphasized ? IM_COL32_WHITE : IM_COL32( 250, 200, 90, Time <= EffectEnd ? Alpha : 80 );
			DrawList.AddQuadFilled( ImVec2( X, CenterY - 6.0f ), ImVec2( X + 5.0f, CenterY ), ImVec2( X, CenterY + 6.0f ), ImVec2( X - 5.0f, CenterY ), Color );
		}
		DrawList.PopClipRect();

		if ( bActive && S.TimelinePart == EDragPart::Delay )
		{
			ImGui::SetTooltip( NEditorCulture::Text( "開始 %.2f 秒", "Start %.2f s" ), Delay );
		}
		else if ( bActive && S.TimelinePart == EDragPart::Burst && Emitter->Bursts.IsValidIndex( S.TimelineBurst ) )
		{
			ImGui::SetTooltip( NEditorCulture::Text( "バースト %.2f 秒", "Burst %.2f s" ), Emitter->Bursts[S.TimelineBurst].Time );
		}
		else if ( !bActive && HoveredBurst != INDEX_NONE )
		{
			ImGui::SetTooltip( NEditorCulture::Text( "バースト %.2f 秒・%d 個\nドラッグで時刻を変える", "Burst %.2f s, %d particles\nDrag to change the time" ), Emitter->Bursts[HoveredBurst].Time, Emitter->Bursts[HoveredBurst].Count );
		}
		else if ( !bActive && bOverBar )
		{
			ImGui::SetItemTooltip( NEditorCulture::Text( "開始 %.2f 秒\nドラッグで開始を動かす", "Start %.2f s\nDrag to move the start" ), Delay );
		}
	}

	void DrawTimeCursor( float32 X, float32 Top, float32 Bottom )
	{
		ImGui::GetWindowDrawList()->AddLine( ImVec2( X, Top ), ImVec2( X, Bottom ), IM_COL32( 255, 110, 90, 255 ), 1.5f );
	}
}

float32 NEffectEditorUI::GetPreviewLength( const FParticleEffectDefinition& Definition )
{
	float32 LastEnd = 0.0f;      // 最後のバーストの粒子が消える時刻。
	float32 LongestLife = 0.0f;
	for ( const FParticleEmitterDefinition& Emitter : Definition.Emitters )
	{
		const float32 Life = SafeTime( Emitter.Lifetime.Max );
		LastEnd = NMath::Max( LastEnd, GetLastBurstTime( Emitter ) + Life );
		LongestLife = NMath::Max( LongestLife, Life );
	}
	const float32 Duration = SafeTime( Definition.Duration );
	if ( Duration > 0.0f )
	{
		return Definition.bLoop ? Duration : Duration + LongestLife;
	}
	return NMath::Max( 2.0f, LastEnd );
}

float32 NEffectEditorUI::GetTimelineHeight( const FEffectEditorState& S )
{
	return RulerHeight + RowHeight * static_cast<float32>( NMath::Clamp( S.Document.Get().Emitters.Num(), 1, MaxVisibleRows ) );
}

void NEffectEditorUI::DrawTimeline( FEffectEditorState& S )
{
	const float32 FullWidth = ImGui::GetContentRegionAvail().x;
	if ( FullWidth < 160.0f )
	{
		return;
	}
	// ドラッグの間は目盛りを変えない。動かした点がマウスから離れていくのを防ぐ
	const float32 Length = NMath::Max( S.TimelinePart != EDragPart::None ? S.TimelineLength : GetPreviewLength( S.Document.Get() ), 0.01f );
	const float32 NameWidth = NMath::Min( 110.0f, FullWidth * 0.3f );
	const int32 NumEmitters = S.Document.Get().Emitters.Num();
	const float32 Width = FullWidth - ( NumEmitters > MaxVisibleRows ? ImGui::GetStyle().ScrollbarSize : 0.0f );
	const ImVec2 Origin = ImGui::GetCursorScreenPos();
	FTimeScale Scale;
	Scale.Left = Origin.x + NameWidth;
	Scale.PixelsPerSecond = ( Width - NameWidth - EndMargin ) / Length;
	const float32 ShownTime = GetShownTime( S, Length );

	DrawRuler( S, Scale, Length, ShownTime, NameWidth, Width );
	DrawTimeCursor( Scale.ToX( ShownTime ), Origin.y, Origin.y + RulerHeight );
	ImGui::PushStyleVar( ImGuiStyleVar_ItemSpacing, ImVec2( 0.0f, 0.0f ) );
	if ( ImGui::BeginChild( "TimelineRows", ImVec2( FullWidth, GetTimelineHeight( S ) - RulerHeight ) ) )
	{
		for ( int32 Index = 0; Index < NumEmitters; ++Index )
		{
			ImGui::PushID( Index );
			DrawEmitterRow( S, Index, Scale, Length, NameWidth, Width );
			ImGui::PopID();
		}
		const float32 RowsTop = Origin.y + RulerHeight;
		DrawTimeCursor( Scale.ToX( ShownTime ), RowsTop, RowsTop + ImGui::GetWindowHeight() );
	}
	ImGui::EndChild();
	ImGui::PopStyleVar();
	// 操作していた項目が消えても（文書を開き直すなど）、つかんだ状態を残さない
	if ( !ImGui::IsAnyItemActive() )
	{
		S.TimelinePart = EDragPart::None;
	}
}
