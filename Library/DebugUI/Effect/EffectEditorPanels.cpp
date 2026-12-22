// SPDX-License-Identifier: MIT
#include "EffectEditorInternal.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Core/Interfaces/Render/IDrawExecutor.h"


#include "Library/Framework/Render/Draw/DrawCommand.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Effect/Geometry/EffectPathGeometry.h"
#include "Library/Framework/Render/Draw/DrawContext.h"

namespace
{
	// 別の入力欄へ移るときは、連続した編集の履歴をそこで区切る。
	bool TrackInputEnd( bool bChanged, TParticleEffectDocument& Document )
	{
		if ( ImGui::IsItemDeactivatedAfterEdit() )
		{
			Document.EndEditSession();
		}
		return bChanged;
	}

	// 最小と最大を並べて編集する。入力されなければ範囲を変えず false を返す。
	bool DrawRange( const char* Label, FParticleRange& Range, float32 Minimum = 0.0f, float32 Maximum = 10000.0f )
	{
		// 別のフィールドを配列として扱わず、入力用の二つの値へ写す。
		float32 Values[2] = { Range.Min, Range.Max };
		if ( !ImGui::DragFloat2( Label, Values, 0.01f, Minimum, Maximum, "%.3f", ImGuiSliderFlags_AlwaysClamp ) )
		{
			return false;
		}
		Range.Min = Values[0];
		Range.Max = Values[1];
		return true;
	}

	// 色を 0..1 の入力へ写し、編集された場合だけ各成分を 0..255 に戻す。
	bool DrawColor( const char* Label, FColor32& Color )
	{
		// 色の入力に使う、赤・緑・青・不透明度。
		float32 Channels[4] = { Color.r / 255.0f, Color.g / 255.0f, Color.b / 255.0f, Color.a / 255.0f };
		if ( !ImGui::ColorEdit4( Label, Channels, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf ) )
		{
			return false;
		}
		// 整数の色へ変換できない入力は、元の色のままにする。
		for ( const float32 Channel : Channels )
		{
			if ( !NMath::IsFinite( Channel ) )
			{
				return false;
			}
		}
		Color = FColor32( static_cast<uint8>( NMath::Clamp( Channels[0], 0.0f, 1.0f ) * 255.0f + 0.5f ), static_cast<uint8>( NMath::Clamp( Channels[1], 0.0f, 1.0f ) * 255.0f + 0.5f ), static_cast<uint8>( NMath::Clamp( Channels[2], 0.0f, 1.0f ) * 255.0f + 0.5f ), static_cast<uint8>( NMath::Clamp( Channels[3], 0.0f, 1.0f ) * 255.0f + 0.5f ) );
		return true;
	}

	// 定義全体の設定をコピー上で編集し、変更があれば既存の履歴へ一度だけ記録する。
	void DrawProperties( FEffectEditorState& S )
	{
		// 編集開始で元の文書が更新されても、画面の入力はこのコピーだけを使う。
		FString Name = S.Document.Get().Name;
		// エミッターが生成を続ける秒数。0 は停止するまで続ける。
		float32 Duration = S.Document.Get().Duration;
		// 継続秒数を過ぎたあと、定義の先頭へ戻すか。
		bool bLoop = S.Document.Get().bLoop;
		// 再現可能な粒子の生成に使うシード。
		uint32 Seed = S.Document.Get().Seed;
		// このフレームで全体の設定が変更されたか。
		bool bChanged = TrackInputEnd( NDebugUI::InputString( NEditorCulture::Text( "名前", "Name" ), Name ), S.Document );
		bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "長さ (秒)", "Duration (s)" ), &Duration, 0.01f, 0.0f, 10000.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), S.Document );
		ImGui::TextDisabled( "%s", NEditorCulture::Text( "0 秒: 止めるまで出し続けます", "0 seconds: emit until stopped" ) );
		bChanged |= TrackInputEnd( ImGui::Checkbox( NEditorCulture::Text( "繰り返す", "Loop" ), &bLoop ), S.Document );
		bChanged |= TrackInputEnd( ImGui::InputScalar( NEditorCulture::Text( "乱数の種", "Seed" ), ImGuiDataType_U32, &Seed ), S.Document );
		ImGui::TextDisabled( NEditorCulture::Text( "形式のバージョン: %d", "Format version: %d" ), S.Document.Get().Version );
		if ( bChanged )
		{
			NParticleEdit::SetProperties( S.Document, Name, Duration, bLoop, Seed, "effect-properties" );
		}
	}

	// 一覧の選択と追加・複製・削除・移動を扱う。配列の変更後は元の参照を使わない。
	void DrawEmitterList( FEffectEditorState& S )
	{
		if ( !S.Document.Get().Emitters.IsValidIndex( S.SelectedEmitter ) )
		{
			S.SelectedEmitter = S.Document.Get().Emitters.IsEmpty() ? INDEX_NONE : 0;
		}
		if ( ImGui::BeginListBox( "##Emitters", ImVec2( -1.0f, 112.0f ) ) )
		{
			// 一覧の表示中は配列のサイズを変えず、選択だけを更新する。
			for ( int32 Index = 0; Index < S.Document.Get().Emitters.Num(); ++Index )
			{
				// 同名のエミッターも、配列上の番号で区別する表示名。
				const FString Label = FString::Printf( "%d  %s", Index + 1, *S.Document.Get().Emitters[Index].Name );
				ImGui::PushID( Index );
				if ( ImGui::Selectable( UI_TEXT( Label ), S.SelectedEmitter == Index ) )
				{
					S.Document.EndEditSession();
					S.SelectedEmitter = Index;
				}
				ImGui::PopID();
			}
			ImGui::EndListBox();
		}
		ImGui::BeginDisabled( S.Document.Get().Emitters.Num() >= FParticleEffectDefinition::MaxEmitters );
		if ( ImGui::Button( NEditorCulture::Text( "エミッターを追加", "Add emitter" ) ) )
		{
			S.SelectedEmitter = NParticleEdit::AddEmitter( S.Document );
		}
		ImGui::SameLine();
		ImGui::BeginDisabled( !S.Document.Get().Emitters.IsValidIndex( S.SelectedEmitter ) );
		if ( ImGui::Button( NEditorCulture::Text( "複製", "Duplicate" ) ) )
		{
			S.SelectedEmitter = NParticleEdit::DuplicateEmitter( S.Document, S.SelectedEmitter );
		}
		ImGui::EndDisabled();
		ImGui::EndDisabled();
		ImGui::BeginDisabled( !S.Document.Get().Emitters.IsValidIndex( S.SelectedEmitter ) );
		if ( ImGui::Button( NEditorCulture::Text( "エミッターを削除", "Delete emitter" ) ) && NParticleEdit::RemoveEmitter( S.Document, S.SelectedEmitter ) )
		{
			S.SelectedEmitter = NMath::Min( S.SelectedEmitter, S.Document.Get().Emitters.Num() - 1 );
		}
		ImGui::SameLine();
		ImGui::BeginDisabled( S.SelectedEmitter <= 0 );
		if ( ImGui::Button( NEditorCulture::Text( "上へ", "Up" ) ) && NParticleEdit::MoveEmitter( S.Document, S.SelectedEmitter, S.SelectedEmitter - 1 ) )
		{
			--S.SelectedEmitter;
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled( S.SelectedEmitter < 0 || S.SelectedEmitter + 1 >= S.Document.Get().Emitters.Num() );
		if ( ImGui::Button( NEditorCulture::Text( "下へ", "Down" ) ) && NParticleEdit::MoveEmitter( S.Document, S.SelectedEmitter, S.SelectedEmitter + 1 ) )
		{
			++S.SelectedEmitter;
		}
		ImGui::EndDisabled();
		ImGui::EndDisabled();
	}

	// 一括生成する時刻と個数を編集する。削除は表示の走査を終えてから行う。
	bool DrawBursts( FParticleEmitterDefinition& Emitter, TParticleEffectDocument& Document )
	{
		// このフレームで生成時刻や個数が変わったか。
		bool bChanged = false;
		if ( ImGui::Button( NEditorCulture::Text( "バーストを追加", "Add burst" ) ) )
		{
			// 末尾へ加え、次回の時刻順への整列でも既存行が移らないようにする。
			FParticleBurst Added;
			Added.Time = Emitter.Bursts.IsEmpty() ? 0.0f : Emitter.Bursts.Last().Time;
			Emitter.Bursts.Add( Added );
			bChanged = true;
		}
		// 走査のあとで削除する行。未指定なら配列を維持する。
		int32 RemoveIndex = INDEX_NONE;
		// 時刻順で表示している、各一括生成の設定。
		for ( int32 Index = 0; Index < Emitter.Bursts.Num(); ++Index )
		{
			ImGui::PushID( Index );
			// 更新対象の一括生成。ループの途中では配列を増減しない。
			FParticleBurst& Burst = Emitter.Bursts[Index];
			// 編集中の行が隣の行と入れ替わらないよう、前後の時刻を境界にする。
			const float32 Earliest = Index > 0 ? NMath::Max( Emitter.Bursts[Index - 1].Time, 0.0f ) : 0.0f;
			// 最後の行は、有限の正の時刻を任意に指定できる。
			const float32 Latest = Index + 1 < Emitter.Bursts.Num() ? NMath::Max( Emitter.Bursts[Index + 1].Time, Earliest ) : TNumericLimits<float32>::Max();
			ImGui::TextDisabled( NEditorCulture::Text( "バースト %d", "Burst %d" ), Index + 1 );
			if ( TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "時刻 (秒)", "Time (s)" ), &Burst.Time, 0.01f, 0.0f, 0.0f, "%.3f" ), Document ) )
			{
				Burst.Time = NMath::Clamp( Burst.Time, Earliest, Latest );
				bChanged = true;
			}
			bChanged |= TrackInputEnd( ImGui::DragInt( NEditorCulture::Text( "個数", "Count" ), &Burst.Count, 1.0f, 0, TNumericLimits<int32>::Max(), "%d", ImGuiSliderFlags_AlwaysClamp ), Document );
			if ( ImGui::SmallButton( NEditorCulture::Text( "バーストを削除", "Remove burst" ) ) )
			{
				RemoveIndex = Index;
			}
			ImGui::PopID();
		}
		if ( RemoveIndex != INDEX_NONE )
		{
			Emitter.Bursts.RemoveAt( RemoveIndex );
			bChanged = true;
		}
		return bChanged;
	}

	// リボンと雷の形を、エミッターのコピー上で編集する。未選択の種類の設定は保持する。
	bool DrawPathSettings( FParticleEmitterDefinition& Emitter, TParticleEffectDocument& Document )
	{
		// 既存の板、帯、枝分かれする雷、固定形状のTree lightningを並べた表示名。
		const char* const KindNames[] = { NEditorCulture::Text( "粒子", "Sprites" ), NEditorCulture::Text( "リボン", "Ribbon" ), NEditorCulture::Text( "枝分かれする雷", "Branch lightning" ), NEditorCulture::Text( "樹状の雷（固定の経路）", "Tree lightning (fixed path)" ) };
		// 編集中の種類を、選択肢の番号へ写す。
		int32 Kind = static_cast<int32>( Emitter.Path.Kind );
		// このフレームに、種類または形の設定が変わったか。
		bool bChanged = false;
		if ( ImGui::Combo( NEditorCulture::Text( "描き方", "Draw as" ), &Kind, KindNames, 4 ) )
		{
			Emitter.Path.Kind = static_cast<FEffectPathDefinition::EKind>( Kind );
			bChanged = true;
		}
		if ( Emitter.Path.Kind == FEffectPathDefinition::EKind::Ribbon )
		{
			bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "途切れる距離 (m)", "Break distance (m)" ), &Emitter.Path.BreakDistance, 0.01f, 0.001f, 10000.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), Document );
		}
		// Treeの共通形状値が不正なら、同じ関数末尾のUV repeat入力も隠す状態。
		bool bTreeCommonPathValid = true;
		if ( Emitter.Path.Kind == FEffectPathDefinition::EKind::Lightning || Emitter.Path.Kind == FEffectPathDefinition::EKind::TreeLightning )
		{
			if ( Emitter.Path.HasInvalidUseTarget() )
			{
				ImGui::TextColored( ImVec4( 1.0f, 0.65f, 0.3f, 1.0f ), "%s", NEditorCulture::Text( "「目標へ届かせる」の値が正しくありません。編集の前に初期値に戻してください。", "Path.UseTarget must be a boolean; reset it before editing." ) );
				if ( ImGui::SmallButton( NEditorCulture::Text( "「目標へ届かせる」を初期値に戻す", "Reset Use target" ) ) )
				{
					Emitter.Path.bUseTarget = false;
					Emitter.Path.ClearInvalidFlags();
					bChanged = true;
				}
			}
			else
			{
				bChanged |= TrackInputEnd( ImGui::Checkbox( NEditorCulture::Text( "目標へ届かせる", "Use target" ), &Emitter.Path.bUseTarget ), Document );
			}
			// Treeの共通形状値をImGuiへ渡す前に有限性と許容範囲を調べる。
			bTreeCommonPathValid = Emitter.Path.Kind != FEffectPathDefinition::EKind::TreeLightning || ( NMath::IsFinite( Emitter.Path.End.x ) && NMath::IsFinite( Emitter.Path.End.y ) && NMath::IsFinite( Emitter.Path.End.z ) && ( Emitter.Path.End.x != 0.0f || Emitter.Path.End.y != 0.0f || Emitter.Path.End.z != 0.0f ) && NMath::Abs( Emitter.Path.End.x ) <= 10000.0f && NMath::Abs( Emitter.Path.End.y ) <= 10000.0f && NMath::Abs( Emitter.Path.End.z ) <= 10000.0f && Emitter.Path.Segments >= 2 && Emitter.Path.Segments <= 128 && Emitter.Path.Branches >= 0 && Emitter.Path.Branches <= 16 && NMath::IsFinite( Emitter.Path.Jitter ) && Emitter.Path.Jitter >= 0.0f && Emitter.Path.Jitter <= 1.0f && NMath::IsFinite( Emitter.Path.BranchLength ) && Emitter.Path.BranchLength >= 0.0f && Emitter.Path.BranchLength <= 2.0f && NMath::IsFinite( Emitter.Path.RefreshHz ) && Emitter.Path.RefreshHz >= 0.0f && NMath::IsFinite( Emitter.Path.UVRepeat ) && Emitter.Path.UVRepeat > 0.0f && Emitter.Path.UVRepeat <= 10000.0f && NMath::IsFinite( Emitter.Path.BreakDistance ) && Emitter.Path.BreakDistance > 0.0f );
			if ( !bTreeCommonPathValid )
			{
				ImGui::TextColored( ImVec4( 1.0f, 0.65f, 0.3f, 1.0f ), "%s", NEditorCulture::Text( "経路の値が正しくありません。編集の前に初期値に戻してください。", "Common tree path values are invalid; reset them before editing." ) );
			}
			if ( Emitter.Path.Kind == FEffectPathDefinition::EKind::TreeLightning && ImGui::SmallButton( NEditorCulture::Text( "経路の値を初期値に戻す", "Reset tree path values" ) ) )
			{
				// 共通パス項目だけ既定値へ戻し、Tree固有の8項目と他の材質を保つ。
				const FEffectPathDefinition Defaults;
				Emitter.Path.End = Defaults.End;
				Emitter.Path.Segments = Defaults.Segments;
				Emitter.Path.Branches = Defaults.Branches;
				Emitter.Path.Jitter = Defaults.Jitter;
				Emitter.Path.BranchLength = Defaults.BranchLength;
				Emitter.Path.RefreshHz = Defaults.RefreshHz;
				Emitter.Path.UVRepeat = Defaults.UVRepeat;
				Emitter.Path.BreakDistance = Defaults.BreakDistance;
				bChanged = true;
			}
			if ( bTreeCommonPathValid )
			{
				bChanged |= TrackInputEnd( ImGui::DragFloat3( NEditorCulture::Text( "終点 (m)", "End position (m)" ), &Emitter.Path.End.x, 0.01f, -10000.0f, 10000.0f, "%.3f" ), Document );
				bChanged |= TrackInputEnd( ImGui::DragInt( NEditorCulture::Text( "分割数", "Segments" ), &Emitter.Path.Segments, 1.0f, 2, 128, "%d", ImGuiSliderFlags_AlwaysClamp ), Document );
				bChanged |= TrackInputEnd( ImGui::DragInt( NEditorCulture::Text( "枝の数", "Branches" ), &Emitter.Path.Branches, 1.0f, 0, 16, "%d", ImGuiSliderFlags_AlwaysClamp ), Document );
				bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "揺れの割合", "Jitter ratio" ), &Emitter.Path.Jitter, 0.005f, 0.0f, Emitter.Path.Kind == FEffectPathDefinition::EKind::TreeLightning ? 1.0f : 10.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), Document );
				bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "枝の長さの割合", "Branch length ratio" ), &Emitter.Path.BranchLength, 0.005f, 0.0f, Emitter.Path.Kind == FEffectPathDefinition::EKind::TreeLightning ? 2.0f : 10.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), Document );
			}
			if ( Emitter.Path.Kind == FEffectPathDefinition::EKind::Lightning )
			{
				bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "形の更新 (Hz)", "Refresh (Hz)" ), &Emitter.Path.RefreshHz, 0.1f, 0.0f, 120.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp ), Document );
			}
			else
			{
				// 編集欄へ渡す前に8項目の範囲と組合せを検査する。
				const TArray<FString> TreeIssues = Emitter.Path.Tree.Validate();
				// 不正値を入力欄へ渡さず、Tree専用Resetで修復できるようにする。
				if ( !TreeIssues.IsEmpty() )
				{
					ImGui::TextColored( ImVec4( 1.0f, 0.65f, 0.3f, 1.0f ), "%s", NEditorCulture::Text( "樹状の設定が正しくありません。編集の前に初期値に戻してください。", "Tree settings are invalid; reset them before editing." ) );
				}
				if ( ImGui::SmallButton( NEditorCulture::Text( "樹状の設定を初期値に戻す", "Reset tree settings" ) ) )
				{
					Emitter.Path.Tree = FEffectLightningTreeDefinition();
					bChanged = true;
				}
				if ( TreeIssues.IsEmpty() )
				{
					// Tree Lightningの段数、枝数、角度、成長と発光設定。
					FEffectLightningTreeDefinition& Tree = Emitter.Path.Tree;
					bChanged |= TrackInputEnd( ImGui::DragInt( NEditorCulture::Text( "枝分かれの深さ", "Tree depth" ), &Tree.Depth, 1.0f, 0, 2, "%d", ImGuiSliderFlags_AlwaysClamp ), Document );
					bChanged |= TrackInputEnd( ImGui::DragInt( NEditorCulture::Text( "枝ごとの小枝", "Children per branch" ), &Tree.ChildBranches, 1.0f, 0, 4, "%d", ImGuiSliderFlags_AlwaysClamp ), Document );
					bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "枝の角度 (度)", "Branch angle (deg)" ), &Tree.BranchAngleDegrees, 0.5f, 5.0f, 85.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp ), Document );
					bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "伸びる時間 (秒)", "Growth seconds" ), &Tree.GrowthSeconds, 0.005f, 0.0f, 10.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), Document );
					bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "枝の遅れ (秒)", "Branch delay (s)" ), &Tree.BranchDelaySeconds, 0.001f, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), Document );
					bChanged |= TrackInputEnd( ImGui::DragInt( NEditorCulture::Text( "放電の回数", "Stroke count" ), &Tree.StrokeCount, 1.0f, 1, 8, "%d", ImGuiSliderFlags_AlwaysClamp ), Document );
					bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "放電の間隔 (秒)", "Stroke interval (s)" ), &Tree.StrokeInterval, 0.005f, NMath::Max( 0.001f, Tree.StrokeSeconds ), 2.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), Document );
					bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "放電の長さ (秒)", "Stroke duration (s)" ), &Tree.StrokeSeconds, 0.001f, 0.0001f, Tree.StrokeInterval, "%.4f", ImGuiSliderFlags_AlwaysClamp ), Document );
				}
			}
		}
		if ( Emitter.Path.Kind != FEffectPathDefinition::EKind::None && ( Emitter.Path.Kind != FEffectPathDefinition::EKind::TreeLightning || bTreeCommonPathValid ) )
		{
			bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "UV の繰り返し", "UV repeat (/m)" ), &Emitter.Path.UVRepeat, 0.01f, 0.001f, 10000.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), Document );
		}
		return bChanged;
	}

	// 使うかどうかを選べる機能の見出し。Status は使用中・要修正の短い表示で、使っていなければ nullptr。
	// 使っている機能は開き、使っていない機能は別のエミッターへ移ったときに閉じる。それ以外は、利用者の開閉を保つ。
	bool DrawOptionalSection( FEffectEditorState& S, FEffectEditorState::ESection Section, const char* Label, const char* Status, bool bContextChanged )
	{
		const bool bInUse = Status != nullptr;
		bool& bOpenedInUse = S.bSectionOpenedInUse[static_cast<int32>( Section )];
		// 編集中に「使う」を外しても、操作していた欄がその場で消えないように閉じない。
		if ( bInUse != bOpenedInUse && ( bInUse || bContextChanged ) )
		{
			ImGui::SetNextItemOpen( bInUse );
			bOpenedInUse = bInUse;
		}
		// 表示が変わっても開閉を保つため、識別には区分の番号だけを使う。
		const FString Title = FString::Printf( "%s%s%s%s###OptionalSection%d", Label, bInUse ? NEditorCulture::Text( "（", " (" ) : "", bInUse ? Status : "", bInUse ? NEditorCulture::Text( "）", ")" ) : "", static_cast<int32>( Section ) );
		ImGui::PushStyleColor( ImGuiCol_Text, ImGui::GetStyleColorVec4( bInUse ? ImGuiCol_Text : ImGuiCol_TextDisabled ) );
		const bool bOpen = ImGui::CollapsingHeader( *Title );
		ImGui::PopStyleColor();
		return bOpen;
	}

	// 選んだエミッターの全項目をコピー上で編集する。変更は最後に一度だけ文書へ反映する。
	void DrawEmitterSettings( FEffectEditorState& S )
	{
		if ( !S.Document.Get().Emitters.IsValidIndex( S.SelectedEmitter ) )
		{
			return;
		}
		// このフレームだけ編集するコピー。履歴を積んだ後も古い文書を参照しない。
		FParticleEmitterDefinition Emitter = S.Document.Get().Emitters[S.SelectedEmitter];
		// どれかの入力が変化した場合だけ、文書を更新する。
		bool bChanged = TrackInputEnd( NDebugUI::InputString( NEditorCulture::Text( "エミッター名", "Emitter name" ), Emitter.Name ), S.Document );
		// 力場UIから伝える入力終了の印。
		bool bForceFieldInputEnded = false;
		// Undo境界を追加する配列操作があったか。
		bool bForceFieldStructureChanged = false;
		// 力場の保存値が変わったか。
		bool bForceFieldChanged = false;
		// Appearance入力だけの履歴session名を選ぶ変更状態。
		bool bAppearanceChanged = false;
		ImGui::TextDisabled( "%s", NEditorCulture::Text( "範囲: 最小 / 最大", "Ranges: minimum / maximum" ) );
		if ( ImGui::CollapsingHeader( NEditorCulture::Text( "発生###SectionEmission", "Emission###SectionEmission" ), ImGuiTreeNodeFlags_DefaultOpen ) )
		{
			bChanged |= TrackInputEnd( ImGui::DragInt( NEditorCulture::Text( "粒子の上限", "Particle limit" ), &Emitter.MaxParticles, 1.0f, 1, FParticleEffectDefinition::MaxParticlesPerEmitter, "%d", ImGuiSliderFlags_AlwaysClamp ), S.Document );
			bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "開始の遅れ (秒)", "Delay (s)" ), &Emitter.Delay, 0.01f, 0.0f, 10000.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), S.Document );
			bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "発生数 (/s)", "Rate (/s)" ), &Emitter.Rate, 0.1f, 0.0f, 100000.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), S.Document );
			bChanged |= TrackInputEnd( DrawRange( NEditorCulture::Text( "寿命 (秒)", "Lifetime (s)" ), Emitter.Lifetime, 0.001f ), S.Document );
			if ( ImGui::TreeNodeEx( NEditorCulture::Text( "バースト", "Bursts" ), ImGuiTreeNodeFlags_DefaultOpen ) )
			{
				bChanged |= DrawBursts( Emitter, S.Document );
				ImGui::TreePop();
			}
		}
		if ( ImGui::CollapsingHeader( NEditorCulture::Text( "形と動き###SectionMotion", "Shape and motion###SectionMotion" ), ImGuiTreeNodeFlags_DefaultOpen ) )
		{
			// 円錐・球・箱の生成位置と向きを選ぶ表示名。
			const char* const ShapeNames[] = { NEditorCulture::Text( "円すい", "Cone" ), NEditorCulture::Text( "球", "Sphere" ), NEditorCulture::Text( "箱", "Box" ) };
			// 画面が編集中に使う形の番号。
			int32 Shape = static_cast<int32>( Emitter.Shape );
			if ( ImGui::Combo( NEditorCulture::Text( "形", "Shape" ), &Shape, ShapeNames, 3 ) )
			{
				Emitter.Shape = static_cast<EParticleShape>( Shape );
				bChanged = true;
			}
			// 選んだ形が使う値だけを表示し、隠した値は変えない。使わない値でも検査で不正になるものは、直せるように残す。
			const bool bBox = Emitter.Shape == EParticleShape::Box;
			const bool bInvalidRadius = !NMath::IsFinite( Emitter.ShapeRadius ) || Emitter.ShapeRadius < 0.0f;
			const bool bInvalidConeAngle = !NMath::IsFinite( Emitter.ConeAngle ) || Emitter.ConeAngle < 0.0f || Emitter.ConeAngle > 180.0f;
			const bool bInvalidBoxSize = !NMath::IsFinite( Emitter.BoxSize.x ) || !NMath::IsFinite( Emitter.BoxSize.y ) || !NMath::IsFinite( Emitter.BoxSize.z ) || Emitter.BoxSize.x < 0.0f || Emitter.BoxSize.y < 0.0f || Emitter.BoxSize.z < 0.0f;
			if ( !bBox || bInvalidRadius )
			{
				bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "半径 (m)", "Radius (m)" ), &Emitter.ShapeRadius, 0.01f, 0.0f, 10000.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), S.Document );
			}
			if ( Emitter.Shape == EParticleShape::Cone || bInvalidConeAngle )
			{
				bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "円すいの角度", "Cone angle (deg)" ), &Emitter.ConeAngle, 0.1f, 0.0f, 180.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp ), S.Document );
			}
			if ( bBox || bInvalidBoxSize )
			{
				bChanged |= TrackInputEnd( ImGui::DragFloat3( NEditorCulture::Text( "箱の大きさ (m)", "Box size (m)" ), &Emitter.BoxSize.x, 0.01f, 0.0f, 10000.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), S.Document );
			}
			bChanged |= TrackInputEnd( ImGui::DragFloat3( NEditorCulture::Text( "方向", "Direction" ), &Emitter.Direction.x, 0.01f, -10000.0f, 10000.0f, "%.3f" ), S.Document );
			bChanged |= TrackInputEnd( DrawRange( NEditorCulture::Text( "速さ (m/s)", "Speed (m/s)" ), Emitter.Speed ), S.Document );
			bChanged |= TrackInputEnd( ImGui::DragFloat3( NEditorCulture::Text( "重力", "Gravity" ), &Emitter.Gravity.x, 0.01f, -10000.0f, 10000.0f, "%.3f" ), S.Document );
			bChanged |= TrackInputEnd( ImGui::DragFloat( NEditorCulture::Text( "空気抵抗", "Drag" ), &Emitter.Drag, 0.01f, 0.0f, 10000.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), S.Document );
			// 生まれた位置に残すか、エフェクトの動きについて来るか。
			const char* const SpaceNames[] = { NEditorCulture::Text( "ワールド", "World" ), NEditorCulture::Text( "ローカル", "Local" ) };
			// 画面が編集中に使う空間の番号。
			int32 Space = static_cast<int32>( Emitter.Space );
			if ( ImGui::Combo( NEditorCulture::Text( "座標", "Space" ), &Space, SpaceNames, 2 ) )
			{
				Emitter.Space = static_cast<EParticleSpace>( Space );
				bChanged = true;
			}
		}
		if ( ImGui::CollapsingHeader( NEditorCulture::Text( "見た目###SectionAppearance", "Appearance###SectionAppearance" ), ImGuiTreeNodeFlags_DefaultOpen ) )
		{
			bChanged |= TrackInputEnd( NDebugUI::FileCombo( NEditorCulture::Text( "画像", "Image" ), Emitter.Texture, S.TextureFiles, NEditorCulture::Text( "（ぼけた点）", "(soft dot)" ) ), S.Document );
			bChanged |= TrackInputEnd( NDebugUI::InputString( NEditorCulture::Text( "画像のパス", "Image path" ), Emitter.Texture ), S.Document );
			if ( ImGui::SmallButton( NEditorCulture::Text( "ぼけた点を使う", "Use soft dot" ) ) )
			{
				Emitter.Texture.Empty();
				bChanged = true;
			}
			// 四角形の粒子を描くマテリアル（Particle ドメインの .gxmaterial。空なら、使わない）。組み込みのものは、パスを直接書く（Engine:/Materials/Particle/Flame.gxmaterial など）
			bChanged |= TrackInputEnd( NDebugUI::FileCombo( NEditorCulture::Text( "マテリアル", "Material" ), Emitter.MaterialAsset, S.MaterialFiles, NEditorCulture::Text( "（なし）", "(none)" ) ), S.Document );
			bChanged |= TrackInputEnd( NDebugUI::InputString( NEditorCulture::Text( "マテリアルのパス", "Material path" ), Emitter.MaterialAsset ), S.Document );
			if ( !Emitter.MaterialAsset.IsEmpty() )
			{
				if ( ImGui::SmallButton( NEditorCulture::Text( "マテリアルを外す", "Use no material" ) ) )
				{
					Emitter.MaterialAsset.Empty();
					bChanged = true;
				}
				ImGui::SameLine();
				if ( ImGui::SmallButton( NEditorCulture::Text( "標準の炎", "Engine flame" ) ) )
				{
					Emitter.MaterialAsset = "Engine:/Materials/Particle/Flame.gxmaterial";
					bChanged = true;
				}
				ImGui::SameLine();
				if ( ImGui::SmallButton( NEditorCulture::Text( "標準の柔らかい光", "Engine soft glow" ) ) )
				{
					Emitter.MaterialAsset = "Engine:/Materials/Particle/SoftGlow.gxmaterial";
					bChanged = true;
				}
			}
			else if ( ImGui::SmallButton( NEditorCulture::Text( "標準の炎のマテリアルを使う", "Use engine flame material" ) ) )
			{
				Emitter.MaterialAsset = "Engine:/Materials/Particle/Flame.gxmaterial";
				bChanged = true;
			}
			// 定義の列挙値と同じ順序にある、合成方法の表示名。
			const char* const BlendNames[] = { NEditorCulture::Text( "アルファ", "Alpha" ), NEditorCulture::Text( "加算", "Add" ) };
			// 画面が編集中に使う合成方法の番号。
			int32 Blend = static_cast<int32>( Emitter.Blend );
			if ( ImGui::Combo( NEditorCulture::Text( "合成", "Blend" ), &Blend, BlendNames, 2 ) )
			{
				Emitter.Blend = static_cast<EParticleBlend>( Blend );
				bChanged = true;
			}
			if ( Emitter.Mesh.Kind != FEffectMeshDefinition::EKind::None )
			{
				ImGui::TextDisabled( "%s", NEditorCulture::Text( "メッシュの向きは固定", "Fixed mesh orientation" ) );
			}
			else if ( Emitter.Path.Kind == FEffectPathDefinition::EKind::None )
			{
				// カメラに合わせる向きと、固定する向き。
				const char* const OrientNames[] = { NEditorCulture::Text( "カメラ", "Camera" ), NEditorCulture::Text( "カメラ（Y 軸だけ）", "Camera Y" ), NEditorCulture::Text( "固定", "Fixed" ) };
				// 画面が編集中に使う板の向きの番号。
				int32 Orient = static_cast<int32>( Emitter.Orient );
				if ( ImGui::Combo( NEditorCulture::Text( "向き", "Orientation" ), &Orient, OrientNames, 3 ) )
				{
					Emitter.Orient = static_cast<EParticleOrient>( Orient );
					bChanged = true;
				}
			}
			else
			{
				ImGui::TextDisabled( "%s", NEditorCulture::Text( "経路の帯は、カメラを向きます", "Path strips face the camera" ) );
			}
			bChanged |= TrackInputEnd( DrawRange( NEditorCulture::Text( "始めの大きさ", "Start size (m)" ), Emitter.StartSize ), S.Document );
			bChanged |= TrackInputEnd( DrawRange( NEditorCulture::Text( "終わりの大きさ", "End size (m)" ), Emitter.EndSize ), S.Document );
			bChanged |= TrackInputEnd( DrawColor( NEditorCulture::Text( "始めの色", "Start color" ), Emitter.StartColor ), S.Document );
			bChanged |= TrackInputEnd( DrawColor( NEditorCulture::Text( "終わりの色", "End color" ), Emitter.EndColor ), S.Document );
			if ( Emitter.Path.Kind == FEffectPathDefinition::EKind::None )
			{
				bChanged |= TrackInputEnd( DrawRange( NEditorCulture::Text( "始めの角度 (度)", "Start angle (deg)" ), Emitter.StartAngle, -360000.0f, 360000.0f ), S.Document );
				bChanged |= TrackInputEnd( DrawRange( NEditorCulture::Text( "回転 (度/s)", "Spin (deg/s)" ), Emitter.Spin, -360000.0f, 360000.0f ), S.Document );
			}
		}

		// ここから下は、使っている機能だけを開いて見せる。
		const bool bContextChanged = S.SectionEmitter != S.SelectedEmitter; // 別のエミッターや文書へ移った直後か。
		S.SectionEmitter = S.SelectedEmitter;
		const char* const InUse = NEditorCulture::Text( "使用中", "in use" );
		const char* const NeedsFix = NEditorCulture::Text( "要修正", "needs a fix" );
		const auto GetStatus = [&]( bool bEnabled, bool bValid ) -> const char* { return !bValid ? NeedsFix : ( bEnabled ? InUse : nullptr ); };
		const bool bHasCurves = !Emitter.Appearance.Size.Keys.IsEmpty() || !Emitter.Appearance.Color.Keys.IsEmpty(); // 寿命に沿って変化させているか。
		if ( DrawOptionalSection( S, FEffectEditorState::ESection::AppearanceCurves, NEditorCulture::Text( "見た目の変化", "Appearance curves" ), GetStatus( bHasCurves, true ), bContextChanged ) )
		{
			bAppearanceChanged = NEffectEditorUI::DrawAppearancePanel( S, Emitter );
			bChanged |= bAppearanceChanged;
		}
		const bool bPathValid = !Emitter.Path.HasInvalidUseTarget(); // 編集の前に直す必要がある値が無いか。
		if ( DrawOptionalSection( S, FEffectEditorState::ESection::Path, NEditorCulture::Text( "リボンと雷", "Ribbon and lightning" ), GetStatus( Emitter.Path.Kind != FEffectPathDefinition::EKind::None, bPathValid ), bContextChanged ) )
		{
			bChanged |= DrawPathSettings( Emitter, S.Document );
		}
		if ( DrawOptionalSection( S, FEffectEditorState::ESection::Flipbook, NEditorCulture::Text( "フリップブック", "Flipbook" ), GetStatus( Emitter.Flipbook.bEnabled, Emitter.Flipbook.IsValidSettings() ), bContextChanged ) )
		{
			bChanged |= NEffectEditorUI::DrawFlipbookPanel( S, Emitter );
		}
		if ( DrawOptionalSection( S, FEffectEditorState::ESection::Mesh, NEditorCulture::Text( "メッシュ", "Mesh geometry" ), GetStatus( Emitter.Mesh.Kind != FEffectMeshDefinition::EKind::None, Emitter.Mesh.IsValidSettings() ), bContextChanged ) )
		{
			bChanged |= NEffectEditorUI::DrawMeshPanel( S, Emitter );
		}
		if ( DrawOptionalSection( S, FEffectEditorState::ESection::Material, NEditorCulture::Text( "材質効果", "Effect material" ), GetStatus( Emitter.Material.bEnabled, true ), bContextChanged ) )
		{
			bChanged |= NEffectEditorUI::DrawMaterialPanel( S, Emitter );
		}
		if ( DrawOptionalSection( S, FEffectEditorState::ESection::UVDistortion, NEditorCulture::Text( "UV のゆがみ", "UV distortion" ), GetStatus( Emitter.Material.Distortion.bEnabled, Emitter.Material.Distortion.IsValidSettings() ), bContextChanged ) )
		{
			bChanged |= NEffectEditorUI::DrawUVDistortionPanel( S, Emitter );
		}
		if ( DrawOptionalSection( S, FEffectEditorState::ESection::ForceFields, NEditorCulture::Text( "力場", "Force fields" ), GetStatus( !Emitter.ForceFields.IsEmpty(), true ), bContextChanged ) )
		{
			bForceFieldChanged = NEffectEditorUI::DrawForceFieldPanel( S, Emitter, bForceFieldInputEnded, bForceFieldStructureChanged );
			bChanged |= bForceFieldChanged;
		}
		if ( bChanged )
		{
			NParticleEdit::SetEmitter( S.Document, S.SelectedEmitter, Emitter, bForceFieldChanged ? "emitter-force-fields" : bAppearanceChanged ? "emitter-appearance" : "emitter-settings" );
		}
		if ( bForceFieldInputEnded || bForceFieldStructureChanged )
		{
			S.Document.EndEditSession();
		}
	}
}

namespace
{
	// 中心・半径で渡されたgeometry sphereを、既存boundsへ包含する。
	// float中心へ丸めた際の誤差も含め、失敗時はboundsを変更しない。
	bool AddCameraBoundsSphere( FVector3 SphereCenter, float64 SphereRadius, FVector3& BoundsCenter, float64& BoundsRadius, bool& bHasBounds )
	{
		if ( !NMath::IsFinite( SphereCenter.x ) || !NMath::IsFinite( SphereCenter.y ) || !NMath::IsFinite( SphereCenter.z ) || !NMath::IsFinite( SphereRadius ) || SphereRadius <= 0.0 )
		{
			return false;
		}
		if ( !bHasBounds )
		{
			BoundsCenter = SphereCenter;
			BoundsRadius = SphereRadius;
			bHasBounds = true;
			return true;
		}
		// 中心差をdoubleで計算し、距離の二乗overflowを避ける。
		// 3軸の中心差。
		const float64 DeltaX = static_cast<float64>( SphereCenter.x ) - BoundsCenter.x;
		const float64 DeltaY = static_cast<float64>( SphereCenter.y ) - BoundsCenter.y;
		const float64 DeltaZ = static_cast<float64>( SphereCenter.z ) - BoundsCenter.z;
		// sphere中心間のdouble距離。
		const float64 CenterDistance = NMath::Sqrt( DeltaX * DeltaX + DeltaY * DeltaY + DeltaZ * DeltaZ );
		if ( !NMath::IsFinite( CenterDistance ) )
		{
			return false;
		}
		if ( CenterDistance + SphereRadius <= BoundsRadius )
		{
			return true;
		}
		if ( CenterDistance + BoundsRadius <= SphereRadius )
		{
			BoundsCenter = SphereCenter;
			BoundsRadius = SphereRadius;
			return true;
		}
		if ( CenterDistance <= 1.0e-12 )
		{
			BoundsRadius = NMath::Max( BoundsRadius, SphereRadius );
			return true;
		}
		// 二つのsphereを両方含む最小sphereの中心と半径。
		// 二つを含めるための新半径と中心移動率。
		const float64 NewRadius = ( CenterDistance + BoundsRadius + SphereRadius ) * 0.5;
		const float64 Move = ( NewRadius - BoundsRadius ) / CenterDistance;
		// 新しい球中心の3軸座標。
		const float64 NewX = static_cast<float64>( BoundsCenter.x ) + DeltaX * Move;
		const float64 NewY = static_cast<float64>( BoundsCenter.y ) + DeltaY * Move;
		const float64 NewZ = static_cast<float64>( BoundsCenter.z ) + DeltaZ * Move;
		if ( !NMath::IsFinite( NewRadius ) || !NMath::IsFinite( NewX ) || !NMath::IsFinite( NewY ) || !NMath::IsFinite( NewZ ) || NewRadius > TNumericLimits<float32>::Max() )
		{
			return false;
		}
		// float中心へ丸めた差分も半径へ足し、包含を維持する。
		const FVector3 RoundedCenter( static_cast<float32>( NewX ), static_cast<float32>( NewY ), static_cast<float32>( NewZ ) );
		// float丸めで失う3軸の差。
		const float64 RoundX = NewX - RoundedCenter.x;
		const float64 RoundY = NewY - RoundedCenter.y;
		const float64 RoundZ = NewZ - RoundedCenter.z;
		const float64 RoundError = NMath::Sqrt( RoundX * RoundX + RoundY * RoundY + RoundZ * RoundZ );
		if ( !NMath::IsFinite( RoundError ) || NewRadius + RoundError > TNumericLimits<float32>::Max() )
		{
			return false;
		}
		BoundsCenter = RoundedCenter;
		BoundsRadius = NewRadius + RoundError;
		return true;
	}

	// bounds計算に使う範囲値が有限で昇順か調べる。bRequirePositiveMinimumで寿命下限も確認する。
	bool IsValidCameraRange( const FParticleRange& Range, bool bRequirePositiveMinimum )
	{
		return NMath::IsFinite( Range.Min ) && NMath::IsFinite( Range.Max ) && Range.Min <= Range.Max && ( bRequirePositiveMinimum ? Range.Min > 0.0f : Range.Min >= 0.0f );
	}

	// bIncludeMeshがtrueなら固定meshも加え、原点・identity transformのboundsへfocusする。移動previewの円運動は対象外。
	bool FocusCameraOnGeometry( FEffectEditorState& S, const FEditorViewport& Viewport, bool bIncludeMesh )
	{
		if ( !Viewport.IsValid() || !NMath::IsFinite( Viewport.FovY ) || Viewport.FovY <= 0.0f || Viewport.FovY >= 3.14159265f || !NMath::IsFinite( Viewport.Near ) || !NMath::IsFinite( Viewport.Far ) || Viewport.Near <= 0.0f || Viewport.Far <= Viewport.Near )
		{
			return false;
		}
		// 複数emitterの保守sphereを包む中心。
		FVector3 BoundsCenter = FVector3::Zero;
		// 複数emitterの保守sphereを包むdouble半径。
		float64 BoundsRadius = 0.0;
		// Treeまたはmesh sphereを一つ以上追加したか。
		bool bHasBounds = false;
		// 空間範囲を調べる定義全体。
		const FParticleEffectDefinition& Definition = S.Document.Get();
		for ( int32 EmitterIndex = 0; EmitterIndex < Definition.Emitters.Num(); ++EmitterIndex )
		{
			// 今回のboundsへ加える定義。
			const FParticleEmitterDefinition& Emitter = Definition.Emitters[EmitterIndex];
			if ( bIncludeMesh && Emitter.Mesh.Kind != FEffectMeshDefinition::EKind::None && ( Emitter.Path.Kind != FEffectPathDefinition::EKind::None || Emitter.Flipbook.bEnabled ) )
			{
				return false;
			}
			if ( Emitter.Path.Kind == FEffectPathDefinition::EKind::TreeLightning )
			{
				if ( !Emitter.Path.Validate().IsEmpty() || !Emitter.Appearance.Size.Validate().IsEmpty() )
				{
					return false;
				}
				// 粒子幅に使う開始時と終了時の最大値。
				const float32 BaseSize = NMath::Max( Emitter.StartSize.Max, Emitter.EndSize.Max );
				if ( !IsValidCameraRange( Emitter.StartSize, false ) || !IsValidCameraRange( Emitter.EndSize, false ) || !NMath::IsFinite( BaseSize ) || BaseSize <= 0.0f )
				{
					return false;
				}
				// Size曲線の最大倍率。空曲線は既定の一倍を使う。
				float32 AppearanceScale = 1.0f;
				if ( !Emitter.Appearance.Size.Keys.IsEmpty() )
				{
					AppearanceScale = 0.0f;
					for ( const FEffectScalarCurve::FKey& Key : Emitter.Appearance.Size.Keys )
					{
						// Tree particle幅へ掛ける倍率候補。
						if ( !NMath::IsFinite( Key.Value ) || Key.Value < 0.0f || Key.Value > 32.0f )
						{
							return false;
						}
						AppearanceScale = NMath::Max( AppearanceScale, Key.Value );
					}
				}
				// 完成形treeを使い、粒子halo分も加えるPath copy。
				FEffectPathDefinition CompletedPath = Emitter.Path;
				CompletedPath.Tree.GrowthSeconds = 0.0f;
				CompletedPath.Tree.BranchDelaySeconds = 0.0f;
				// 最も太いparticle幅に対する最大halo半幅。
				const float32 HaloPadding = BaseSize * AppearanceScale * 1.5f;
				// Tree helperが返すemitter sphereの中心。
				FVector3 EmitterCenter = FVector3::Zero;
				// Tree helperが返すemitter sphereの半径。
				float32 EmitterRadius = 0.0f;
				if ( !NMath::IsFinite( HaloPadding ) || HaloPadding <= 0.0f || !NEffectPath::GetTreeLightningBounds( CompletedPath, FVector3::Zero, CompletedPath.End, HaloPadding, EmitterCenter, EmitterRadius ) || !AddCameraBoundsSphere( EmitterCenter, EmitterRadius, BoundsCenter, BoundsRadius, bHasBounds ) )
				{
					return false;
				}
				continue;
			}
			if ( !bIncludeMesh || Emitter.Mesh.Kind == FEffectMeshDefinition::EKind::None )
			{
				continue;
			}
			if ( !Emitter.Mesh.IsValidSettings() || Emitter.Path.Kind != FEffectPathDefinition::EKind::None || Emitter.Flipbook.bEnabled || !Emitter.Flipbook.Validate().IsEmpty() || !Emitter.Appearance.Size.Validate().IsEmpty() )
			{
				return false;
			}
			if ( Emitter.Shape != EParticleShape::Cone && Emitter.Shape != EParticleShape::Sphere && Emitter.Shape != EParticleShape::Box )
			{
				return false;
			}
			if ( !IsValidCameraRange( Emitter.StartSize, false ) || !IsValidCameraRange( Emitter.EndSize, false ) || !IsValidCameraRange( Emitter.Lifetime, true ) || !IsValidCameraRange( Emitter.Speed, false ) || !NMath::IsFinite( Emitter.ShapeRadius ) || Emitter.ShapeRadius < 0.0f || !NMath::IsFinite( Emitter.BoxSize.x ) || !NMath::IsFinite( Emitter.BoxSize.y ) || !NMath::IsFinite( Emitter.BoxSize.z ) || Emitter.BoxSize.x < 0.0f || Emitter.BoxSize.y < 0.0f || Emitter.BoxSize.z < 0.0f || !NMath::IsFinite( Emitter.Gravity.x ) || !NMath::IsFinite( Emitter.Gravity.y ) || !NMath::IsFinite( Emitter.Gravity.z ) || !NMath::IsFinite( Emitter.Drag ) || Emitter.Drag < 0.0f )
			{
				return false;
			}
			if ( !NMath::IsFinite( Emitter.ConeAngle ) || Emitter.ConeAngle < 0.0f || Emitter.ConeAngle > 180.0f || !NMath::IsFinite( Emitter.Direction.x ) || !NMath::IsFinite( Emitter.Direction.y ) || !NMath::IsFinite( Emitter.Direction.z ) )
			{
				return false;
			}
			// doubleで計算したspawn軸の長さ二乗。
			const float64 DirectionLengthSquared = static_cast<float64>( Emitter.Direction.x ) * Emitter.Direction.x + static_cast<float64>( Emitter.Direction.y ) * Emitter.Direction.y + static_cast<float64>( Emitter.Direction.z ) * Emitter.Direction.z;
			if ( !NMath::IsFinite( DirectionLengthSquared ) || DirectionLengthSquared < 1.0e-12 )
			{
				return false;
			}
			// meshの最大辺とAppearance倍率を有限精度で求める。
			float64 AppearanceScale = 1.0;
			if ( !Emitter.Appearance.Size.Keys.IsEmpty() )
			{
				AppearanceScale = 0.0;
				for ( const FEffectScalarCurve::FKey& Key : Emitter.Appearance.Size.Keys )
				{
					// size倍率の上限候補。
					if ( !NMath::IsFinite( Key.Value ) || Key.Value < 0.0f || Key.Value > 32.0f )
					{
						return false;
					}
					AppearanceScale = NMath::Max( AppearanceScale, static_cast<float64>( Key.Value ) );
				}
			}
			// start/end sizeの最大値。
			const float64 BaseSize = NMath::Max( static_cast<float64>( Emitter.StartSize.Max ), static_cast<float64>( Emitter.EndSize.Max ) );
			// Planeは半辺の対角、Ringは外半径の係数。
			const float64 ShapeFactor = Emitter.Mesh.Kind == FEffectMeshDefinition::EKind::Plane ? NMath::Sqrt( 0.5 ) : 0.5;
			// sizeとAppearanceを反映したmesh半径。
			const float64 MeshRadius = BaseSize * AppearanceScale * ShapeFactor;
			// Cone・Sphereは半径、Boxは半対角をspawn範囲へ使う。
			float64 SpawnRadius = Emitter.Shape == EParticleShape::Box ? 0.5 * NMath::Sqrt( static_cast<float64>( Emitter.BoxSize.x ) * Emitter.BoxSize.x + static_cast<float64>( Emitter.BoxSize.y ) * Emitter.BoxSize.y + static_cast<float64>( Emitter.BoxSize.z ) * Emitter.BoxSize.z ) : static_cast<float64>( Emitter.ShapeRadius );
			// 寿命全体の移動に使う最大時間。
			const float64 Lifetime = Emitter.Lifetime.Max;
			// 重力加速度ベクトルの長さ。
			const float64 GravityLength = NMath::Sqrt( static_cast<float64>( Emitter.Gravity.x ) * Emitter.Gravity.x + static_cast<float64>( Emitter.Gravity.y ) * Emitter.Gravity.y + static_cast<float64>( Emitter.Gravity.z ) * Emitter.Gravity.z );
			// speedと重力が寿命中に作る保守移動距離。
			const float64 TravelRadius = static_cast<float64>( Emitter.Speed.Max ) * Lifetime + GravityLength * Lifetime * Lifetime;
			// mesh外周、spawn、移動の合計保守半径。
			const float64 EmitterRadius = MeshRadius + SpawnRadius + TravelRadius;
			if ( !NMath::IsFinite( EmitterRadius ) || EmitterRadius <= 0.0 || EmitterRadius > TNumericLimits<float32>::Max() || !AddCameraBoundsSphere( FVector3::Zero, EmitterRadius, BoundsCenter, BoundsRadius, bHasBounds ) )
			{
				return false;
			}
		}
		if ( !bHasBounds || !NMath::IsFinite( BoundsCenter.x ) || !NMath::IsFinite( BoundsCenter.y ) || !NMath::IsFinite( BoundsCenter.z ) || !NMath::IsFinite( BoundsRadius ) || BoundsRadius <= 0.0 || BoundsRadius > FEditorCamera::MaxDistance )
		{
			return false;
		}
		// doubleで計算した範囲をcamera APIのfloatへ安全に渡す。
		const float32 SafeBoundsRadius = static_cast<float32>( BoundsRadius );
		if ( !NMath::IsFinite( SafeBoundsRadius ) || SafeBoundsRadius <= 0.0f )
		{
			return false;
		}
		// focusで収まらない異常値を検出できるよう、変更前cameraを保存する。
		const FEditorCamera PreviousCamera = S.Camera;
		S.Camera.Focus( BoundsCenter, SafeBoundsRadius, Viewport );
		// 球中心の奥行きと投影位置。
		FVector2 CenterPixel;
		// カメラ前方に沿った球中心までの距離。
		float32 CenterDepth = 0.0f;
		if ( !S.Camera.WorldToScreen( Viewport, BoundsCenter, CenterPixel, &CenterDepth ) || !NMath::IsFinite( CenterDepth ) || !NMath::IsFinite( CenterPixel.x ) || !NMath::IsFinite( CenterPixel.y ) )
		{
			S.Camera = PreviousCamera;
			return false;
		}
		if ( CenterDepth - SafeBoundsRadius <= Viewport.Near || CenterDepth + SafeBoundsRadius >= Viewport.Far )
		{
			S.Camera = PreviousCamera;
			return false;
		}
		// 縦横の半視野角のうち狭い方を使った、球の角度方向の収まり。
		const float32 HalfFovY = Viewport.FovY * 0.5f;
		const float32 HalfFovX = NMath::Atan( NMath::Tan( HalfFovY ) * Viewport.GetAspect() );
		const float32 LimitingHalfFov = NMath::Min( HalfFovX, HalfFovY );
		if ( !NMath::IsFinite( LimitingHalfFov ) || LimitingHalfFov <= 0.0f || SafeBoundsRadius > CenterDepth * NMath::Sin( LimitingHalfFov ) * 0.92f || CenterPixel.x < 1.0f || CenterPixel.y < 1.0f || CenterPixel.x > Viewport.Width - 1.0f || CenterPixel.y > Viewport.Height - 1.0f )
		{
			S.Camera = PreviousCamera;
			return false;
		}
		return true;
	}
}

namespace NEffectEditorUI
{
	// 文書内で最初の、有効な動的終点つきの雷エミッターを返す。選択中のエミッターには依存しない。
	const FParticleEmitterDefinition* FindTargetPathEmitter( const FParticleEffectDefinition& Document )
	{
		for ( const FParticleEmitterDefinition& Emitter : Document.Emitters )
		{
			// 雷系の種類で、終点の指定が有効かつ型不正でない。
			const bool bLightning = Emitter.Path.Kind == FEffectPathDefinition::EKind::Lightning || Emitter.Path.Kind == FEffectPathDefinition::EKind::TreeLightning;
			if ( bLightning && Emitter.Path.bUseTarget && !Emitter.Path.HasInvalidUseTarget() )
			{
				return &Emitter;
			}
		}
		return nullptr;
	}

	// 動的終点つきの雷が文書にあるときだけ、画面上のクリック位置から水平面へ試し再生の終点を置く。
	bool SetPreviewTargetFromScreenRay( FEffectEditorState& S, float32 PixelX, float32 PixelY )
	{
		if ( !S.View.IsValid() || !NMath::IsFinite( PixelX ) || !NMath::IsFinite( PixelY ) || PixelX < 0.0f || PixelY < 0.0f || PixelX >= S.View.Width || PixelY >= S.View.Height || FindTargetPathEmitter( S.Document.Get() ) == nullptr )
		{
			return false;
		}
		const FEditorRay Ray = S.Camera.ScreenToRay( S.View, PixelX, PixelY );
		float32 T = 0.0f;
		if ( !NWorldEditor::RayVsPlane( Ray, FVector3::Zero, FVector3::Up, T ) )
		{
			return false;
		}
		const FVector3 Target = Ray.PointAt( T );
		if ( !NMath::IsFinite( Target.x ) || !NMath::IsFinite( Target.y ) || !NMath::IsFinite( Target.z ) )
		{
			return false;
		}
		S.PreviewTargetPosition = Target;
		S.bPreviewTargetEnabled = true;
		return true;
	}

	// 開いた・複製した文書に動的終点つきの雷があるときだけ、終点を有効にして全体focusを一度保留する。
	void ApplyInitialPreviewTarget( FEffectEditorState& S )
	{
		if ( FindTargetPathEmitter( S.Document.Get() ) == nullptr )
		{
			return;
		}
		S.bPreviewTargetEnabled = true;
		// 通常の全体focusより、終点を含む範囲を優先する。
		S.bPreviewTargetCameraFocusPending = true;
		S.bTreeCameraFocusPending = false;
		S.bEffectGeometryCameraFocusPending = false;
	}

	// 発生位置と試し再生の終点を結ぶ雷が収まる球へカメラを合わせる。揺れの大きさは雷の設定を使う。
	bool FocusCameraOnPreviewTarget( FEffectEditorState& S, const FEditorViewport& Viewport )
	{
		const FParticleEmitterDefinition* Emitter = FindTargetPathEmitter( S.Document.Get() );
		if ( !S.bPreviewTargetEnabled || !Viewport.IsValid() || Emitter == nullptr )
		{
			return false;
		}
		const FTransform Transform = GetPreviewEmitterTransform( S );
		const FVector3 Points[2] = { Transform.Position, S.PreviewTargetPosition };
		for ( const FVector3& Point : Points )
		{
			if ( !NMath::IsFinite( Point.x ) || !NMath::IsFinite( Point.y ) || !NMath::IsFinite( Point.z ) )
			{
				return false;
			}
		}
		const FVector3 Center = ( Points[0] + Points[1] ) * 0.5f;
		// 揺れは主雷の長さの割合なので、半分の長さに掛けて余白へ足す。
		const float32 Jitter = NMath::IsFinite( Emitter->Path.Jitter ) ? NMath::Clamp( Emitter->Path.Jitter, 0.0f, 1.0f ) : 0.0f;
		float32 Radius = ( Points[1] - Points[0] ).Length() * 0.5f * ( 1.0f + Jitter );
		Radius = NMath::Max( Radius + 0.25f, 0.5f );
		if ( !NMath::IsFinite( Center.x ) || !NMath::IsFinite( Center.y ) || !NMath::IsFinite( Center.z ) || !NMath::IsFinite( Radius ) || Radius > FEditorCamera::MaxDistance )
		{
			return false;
		}
		const FEditorCamera Previous = S.Camera;
		S.Camera.Focus( Center, Radius, Viewport );
		FVector2 Pixel;
		float32 Depth = 0.0f;
		if ( !S.Camera.WorldToScreen( Viewport, Center, Pixel, &Depth ) || !NMath::IsFinite( Depth ) || Depth - Radius <= Viewport.Near || Depth + Radius >= Viewport.Far || Pixel.x < 1.0f || Pixel.y < 1.0f || Pixel.x > Viewport.Width - 1.0f || Pixel.y > Viewport.Height - 1.0f )
		{
			S.Camera = Previous;
			return false;
		}
		return true;
	}
}

// Tree専用の完成形boundsを既存どおり使い、無効・空なら元cameraを保つ。
bool NEffectEditorUI::FocusCameraOnTree( FEffectEditorState& S, const FEditorViewport& Viewport )
{
	return FocusCameraOnGeometry( S, Viewport, false );
}

// Treeと固定meshを包むboundsへcameraを合わせ、無効・空なら元cameraを保つ。
bool NEffectEditorUI::FocusCameraOnEffectGeometry( FEffectEditorState& S, const FEditorViewport& Viewport )
{
	for ( const FParticleEmitterDefinition& Emitter : S.Document.Get().Emitters )
	{
		// 現在の力場の有無だけを確かめる定義。
		if ( !Emitter.ForceFields.IsEmpty() )
		{
			return FocusCameraOnForceFields( S, Viewport );
		}
	}
	return FocusCameraOnGeometry( S, Viewport, true );
}

// pending focusを消費して一度だけ適用し、その後の手動camera操作を保護する。
bool NEffectEditorUI::ApplyPendingTreeCameraFocus( FEffectEditorState& S, const FEditorViewport& Viewport )
{
	if ( !S.bTreeCameraFocusPending )
	{
		return false;
	}
	S.bTreeCameraFocusPending = false;
	return FocusCameraOnTree( S, Viewport );
}

// pending focusを消費して一度だけ適用し、その後の手動camera操作を保護する。
bool NEffectEditorUI::ApplyPendingEffectCameraFocus( FEffectEditorState& S, const FEditorViewport& Viewport )
{
	if ( !S.bEffectGeometryCameraFocusPending )
	{
		return false;
	}
	S.bEffectGeometryCameraFocusPending = false;
	S.bTreeCameraFocusPending = false;
	return FocusCameraOnEffectGeometry( S, Viewport );
}

// 文書にTree・mesh・力場がある場合だけopen/reset後のfocusを一度保留する。
void NEffectEditorUI::SetPendingEffectCameraFocus( FEffectEditorState& S, const FParticleEffectDefinition& Definition )
{
	S.bTreeCameraFocusPending = false;
	S.bEffectGeometryCameraFocusPending = false;
	for ( const FParticleEmitterDefinition& Emitter : Definition.Emitters )
	{
		// pending判定に使う現在のemitter。
		if ( Emitter.Path.Kind == FEffectPathDefinition::EKind::TreeLightning )
		{
			S.bTreeCameraFocusPending = true;
		}
		if ( Emitter.Path.Kind == FEffectPathDefinition::EKind::TreeLightning || Emitter.Mesh.Kind != FEffectMeshDefinition::EKind::None || !Emitter.ForceFields.IsEmpty() )
		{
			S.bEffectGeometryCameraFocusPending = true;
		}
	}
}

// 全体設定と選択したエミッターを、親が用意したスクロール領域へ表示する。
void NEffectEditorUI::DrawDefinitionPanel( FEffectEditorState& S )
{
	ImGui::PushItemWidth( -135.0f );
	if ( ImGui::CollapsingHeader( NEditorCulture::Text( "エフェクト全体###SectionEffect", "Effect###SectionEffect" ), ImGuiTreeNodeFlags_DefaultOpen ) )
	{
		DrawProperties( S );
	}
	if ( ImGui::CollapsingHeader( NEditorCulture::Text( "使っているワールド", "Used by (worlds)" ) ) )
	{
		NDebugUI::DrawAssetUsesPanel( S.Uses, S.FilePath );
	}
	ImGui::SeparatorText( NEditorCulture::Text( "エミッター", "Emitters" ) );
	DrawEmitterList( S );
	ImGui::Separator();
	DrawEmitterSettings( S );
	ImGui::PopItemWidth();
}

namespace
{
	// 雷の試し再生だけに使う終点を操作する。
	void DrawPreviewTargetControls( FEffectEditorState& S )
	{
		ImGui::Checkbox( NEditorCulture::Text( "プレビューの目標を使う", "Enable preview target" ), &S.bPreviewTargetEnabled );
		// 雷があるのに、試し再生の終点が無効なときの案内。
		if ( !S.bPreviewTargetEnabled )
		{
			ImGui::TextDisabled( "%s", NEditorCulture::Text( "プレビュー対象が無効", "Preview target off" ) );
		}
		if ( !NMath::IsFinite( S.PreviewTargetPosition.x ) || !NMath::IsFinite( S.PreviewTargetPosition.y ) || !NMath::IsFinite( S.PreviewTargetPosition.z ) )
		{
			ImGui::TextColored( ImVec4( 1.0f, 0.45f, 0.4f, 1.0f ), "%s", NEditorCulture::Text( "プレビューの目標が正しくありません。編集の前に初期値に戻してください。", "Preview target is invalid; reset it before editing." ) );
			if ( ImGui::SmallButton( NEditorCulture::Text( "プレビューの目標を初期値に戻す", "Reset preview target" ) ) )
			{
				S.PreviewTargetPosition = FVector3( 0.0f, 1.0f, 0.0f );
			}
		}
		else
		{
			ImGui::DragFloat3( NEditorCulture::Text( "プレビューの目標 (m)", "Preview target (world m)" ), &S.PreviewTargetPosition.x, 0.01f, -10000.0f, 10000.0f, "%.3f" );
		}
		if ( ImGui::Button( NEditorCulture::Text( "目標を初期値に戻す", "Reset target" ) ) )
		{
			S.PreviewTargetPosition = FVector3( 0.0f, 1.0f, 0.0f );
			S.bPreviewTargetEnabled = false;
		}
		ImGui::SameLine();
		if ( ImGui::Button( NEditorCulture::Text( "目標を表示", "Focus target" ) ) )
		{
			S.bPreviewTargetCameraFocusPending = true;
		}
		ImGui::SameLine();
		ImGui::Checkbox( NEditorCulture::Text( "目標の目印", "Target guides" ), &S.bShowPreviewTargetGuides );
	}
}

// 試し再生の操作とカメラ入力を扱い、専用の描画先を画像として表示する。
void NEffectEditorUI::DrawPreview( FEffectEditorState& S )
{
	if ( ImGui::Button( S.bPlaying ? NEditorCulture::Text( "一時停止", "Pause" ) : NEditorCulture::Text( "再生", "Play" ) ) )
	{
		S.bPlaying = !S.bPlaying;
	}
	ImGui::SameLine();
	if ( ImGui::Button( NEditorCulture::Text( "最初から", "Restart" ) ) )
	{
		NDebugUI::RestartEffectPreview( S );
	}
	ImGui::SameLine();
	ImGui::Checkbox( NEditorCulture::Text( "繰り返し再生", "Repeat preview" ), &S.bRepeatPreview );
	ImGui::SameLine();
	ImGui::TextDisabled( NEditorCulture::Text( "粒子 %d 個", "%d particles" ), S.Playback.IsValid() ? S.Playback->GetNumParticles() : 0 );
	if ( ImGui::Checkbox( NEditorCulture::Text( "エミッターを動かす", "Move emitter preview" ), &S.bPreviewMotion ) )
	{
		NDebugUI::RestartEffectPreview( S );
	}
	ImGui::SameLine();
	ImGui::TextDisabled( "%s", NEditorCulture::Text( "プレビューだけの設定", "Preview only" ) );
	// 終点の操作は、終点を使う雷があるときだけ意味を持つ。
	if ( NEffectEditorUI::FindTargetPathEmitter( S.Document.Get() ) != nullptr )
	{
		DrawPreviewTargetControls( S );
	}
	ImGui::SetNextItemWidth( 130.0f );
	ImGui::SliderFloat( NEditorCulture::Text( "速さ", "Speed" ), &S.PreviewSpeed, 0.05f, 4.0f, "x%.2f", ImGuiSliderFlags_AlwaysClamp );
	ImGui::SameLine();
	if ( ImGui::Button( NEditorCulture::Text( "カメラを戻す", "Reset camera" ) ) )
	{
		S.Camera = FEditorCamera();
		S.Camera.Distance = 5.0f;
		// reset後に実viewportで一度だけTree・meshの全体を合わせる。
		NEffectEditorUI::SetPendingEffectCameraFocus( S, S.Document.Get() );
	}
	if ( !S.Issues.IsEmpty() )
	{
		ImGui::BeginChild( "EffectValidation", ImVec2( 0.0f, 90.0f ), ImGuiChildFlags_Borders );
		// 再生や保存を止めている理由を、編集している値と同じ画面で示す。
		for ( const FParticleIssue& Issue : S.Issues )
		{
			if ( Issue.Emitter >= 0 )
			{
				ImGui::Text( NEditorCulture::Text( "エミッター %d", "Emitter %d" ), Issue.Emitter + 1 );
			}
			ImGui::PushStyleColor( ImGuiCol_Text, Issue.bError ? ImVec4( 1.0f, 0.45f, 0.4f, 1.0f ) : ImVec4( 1.0f, 0.8f, 0.35f, 1.0f ) );
			ImGui::TextWrapped( "%s: %s", Issue.bError ? NEditorCulture::Text( "エラー", "Error" ) : NEditorCulture::Text( "警告", "Warning" ), UI_TEXT( Issue.Message ) );
			ImGui::PopStyleColor();
		}
		ImGui::EndChild();
	}
	// プレビューを描く領域の左上。入力用の領域を作る前に記録する。
	const ImVec2 Origin = ImGui::GetCursorScreenPos();
	// 親の残り領域を、入力と画像の表示にそのまま使う。
	const ImVec2 Size = ImGui::GetContentRegionAvail();
	if ( Size.x < 16.0f || Size.y < 16.0f )
	{
		return;
	}
	// 大きなウィンドウでも縦横比を保ち、描画先の辺を 2048 以内にする。
	const float32 RenderScale = NMath::Min( 1.0f, 2048.0f / NMath::Max( Size.x, Size.y ) );
	S.View.Width = NMath::Clamp( static_cast<int32>( Size.x * RenderScale ), 2, 2048 );
	S.View.Height = NMath::Clamp( static_cast<int32>( Size.y * RenderScale ), 2, 2048 );
	// 実際のviewport比率が確定したこの時点で、open/reset時のfocusを一度だけ適用する。
	NEffectEditorUI::ApplyPendingEffectCameraFocus( S, S.View );
	ImGui::InvisibleButton( "##EffectPreview", Size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight );
	// この領域の上で操作されたマウスだけをカメラへ渡す。
	const ImGuiIO& Input = ImGui::GetIO();
	const bool bPreviewHovered = ImGui::IsItemHovered();
	const float32 MouseX = ( Input.MousePos.x - Origin.x ) * RenderScale;
	const float32 MouseY = ( Input.MousePos.y - Origin.y ) * RenderScale;
	const FEditorRay MouseRay = S.Camera.ScreenToRay( S.View, MouseX, MouseY );
	bool bGizmoCaptured = S.PreviewTargetDrag.IsActive();
	FEditorGizmoFrame TargetGizmoFrame;
	const bool bCanShowTargetGizmo = S.bPreviewTargetEnabled && NEffectEditorUI::FindTargetPathEmitter( S.Document.Get() ) != nullptr && NMath::IsFinite( S.PreviewTargetPosition.x ) && NMath::IsFinite( S.PreviewTargetPosition.y ) && NMath::IsFinite( S.PreviewTargetPosition.z );
	if ( bCanShowTargetGizmo )
	{
		TargetGizmoFrame = NWorldEditor::MakeGizmoFrame( S.Camera, S.View, S.PreviewTargetPosition, FQuaternion::Identity );
		if ( !S.PreviewTargetDrag.IsActive() && bPreviewHovered && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
		{
			const EEditorGizmoHandle Handle = NWorldEditor::HitTestGizmo( TargetGizmoFrame, EEditorGizmoMode::Translate, MouseRay );
			if ( Handle != EEditorGizmoHandle::None && S.PreviewTargetDrag.Begin( TargetGizmoFrame, EEditorGizmoMode::Translate, Handle, MouseRay, S.Camera ) )
			{
				S.PreviewTargetDragStart = S.PreviewTargetPosition;
				bGizmoCaptured = true;
			}
			else
			{
				NEffectEditorUI::SetPreviewTargetFromScreenRay( S, MouseX, MouseY );
			}
		}
		if ( S.PreviewTargetDrag.IsActive() )
		{
			if ( ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
			{
				const FEditorGizmoDelta Delta = S.PreviewTargetDrag.Update( MouseRay );
				S.PreviewTargetPosition = NWorldEditor::ApplyGizmoDeltaToPoint( S.PreviewTargetDragStart, Delta, EEditorGizmoMode::Translate, S.PreviewTargetDrag.GetFrame() );
			}
			else
			{
				S.PreviewTargetDrag.End();
			}
			bGizmoCaptured = true;
		}
	}
	if ( ImGui::IsItemActive() && !bGizmoCaptured )
	{
		if ( ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
		{
			S.Camera.Orbit( Input.MouseDelta.x, Input.MouseDelta.y );
		}
		else
		{
			S.Camera.Pan( S.View, Input.MouseDelta.x * RenderScale, Input.MouseDelta.y * RenderScale );
		}
	}
	if ( bPreviewHovered && Input.MouseWheel != 0.0f && !bGizmoCaptured )
	{
		S.Camera.Zoom( Input.MouseWheel );
	}
	if ( S.bPreviewTargetCameraFocusPending )
	{
		S.bPreviewTargetCameraFocusPending = false;
		NEffectEditorUI::FocusCameraOnPreviewTarget( S, S.View );
	}
	// 描画の実行は既存の窓口へ渡し、描画先の作成と状態の復元は Surface に任せる。
	IDrawExecutor* Executor = GetAppSubsystem<IDrawExecutor>();
	// 力場の範囲線を一時記録する描画buffer。
	FDrawBuffer GuideBuffer;
	// 力場の範囲線を記録する窓口。
	FDrawContext GuideDraw( GuideBuffer );
	NEffectEditorUI::RecordForceFieldGuides( S, GuideDraw );
	NEffectEditorUI::RecordPreviewTargetGuides( S, GuideDraw );
	// 寿命中にsurfaceへ渡す、範囲線コマンドのview。
	const FDrawSpan GuideSpan { GuideBuffer.Words.GetData(), GuideBuffer.Words.Num() };
	// 描画先へgrid・playback・力場範囲を描けたか。
	const bool bRendered = Executor != nullptr && S.Surface.Render( S.Camera, S.View, S.Playback.Get(), *Executor, GuideSpan );
	if ( bRendered && S.Surface.GetHandle() >= 0 )
	{
		ImGui::GetWindowDrawList()->AddImage( NDebugUI::GetImGuiTexture( S.Surface.GetHandle() ), Origin, ImVec2( Origin.x + Size.x, Origin.y + Size.y ) );
	}
	else
	{
		ImGui::GetWindowDrawList()->AddText( ImVec2( Origin.x + 12.0f, Origin.y + 12.0f ), IM_COL32( 230, 230, 230, 255 ), NEditorCulture::Text( "プレビューを表示できません", "Preview unavailable" ) );
	}
	if ( bCanShowTargetGizmo )
	{
		const ImU32 Colors[3] = { IM_COL32( 255, 90, 80, 255 ), IM_COL32( 100, 255, 120, 255 ), IM_COL32( 90, 160, 255, 255 ) };
		for ( int32 Axis = 0; Axis < 3; ++Axis )
		{
			FVector3 A;
			FVector3 B;
			NWorldEditor::GetGizmoAxisSegment( TargetGizmoFrame, Axis, A, B );
			FVector2 PixelA;
			FVector2 PixelB;
			if ( S.Camera.ProjectSegment( S.View, A, B, PixelA, PixelB ) )
			{
				ImGui::GetWindowDrawList()->AddLine( ImVec2( Origin.x + PixelA.x / RenderScale, Origin.y + PixelA.y / RenderScale ), ImVec2( Origin.x + PixelB.x / RenderScale, Origin.y + PixelB.y / RenderScale ), Colors[Axis], 2.0f );
			}
		}
	}
}
