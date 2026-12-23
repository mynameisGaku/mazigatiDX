// SPDX-License-Identifier: MIT
#include "EffectEditorInternal.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/DebugUI/Effect/EffectIssueText.h"


#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Effect/Geometry/EffectFlipbookFrames.h"
#include "Library/Framework/Engine/Engine.h"

namespace
{
	// 入力欄を離れたときに同じ文書の履歴区切りを閉じる。
	bool TrackFlipbookInputEnd( bool bChanged, TParticleEffectDocument& Document )
	{
		if ( ImGui::IsItemDeactivatedAfterEdit() )
		{
			Document.EndEditSession();
		}
		return bChanged;
	}

	// 選択番号とFlipbook定義を組み合わせ、資産検証の使い回し範囲を決める。
	uint64 MakeFlipbookValidationKey( int32 EmitterIndex, const FEffectFlipbookDefinition& Definition )
	{
		// emitter番号を定義hashへ混ぜる初期値。
		const uint64 IndexHash = static_cast<uint64>( static_cast<uint32>( EmitterIndex + 1 ) ) * 0x9E3779B185EBCA87ull;
		return Definition.ComputeHash() ^ IndexHash;
	}
}

bool NEffectEditorUI::DrawFlipbookPanel( FEffectEditorState& State, FParticleEmitterDefinition& Emitter )
{
	// 変更を選択中emitterへまとめる状態。
	bool bChanged = false;
	// Flipbookだけを既定値へ戻す。
	if ( ImGui::SmallButton( NEditorCulture::Text( "フリップブックを初期値に戻す", "Reset flipbook" ) ) )
	{
		Emitter.Flipbook = FEffectFlipbookDefinition();
		State.FlipbookValidationCacheKey = ~0ull;
		State.Document.EndEditSession();
		bChanged = true;
	}
	// 壊れたJSON由来の型や範囲外値はImGuiへ渡さず、修復手段を示す。
	const TArray<FString> DefinitionIssues = Emitter.Flipbook.Validate();
	if ( !DefinitionIssues.IsEmpty() )
	{
		ImGui::TextColored( ImVec4( 1.0f, 0.65f, 0.3f, 1.0f ), "%s", NEditorCulture::Text( "フリップブックの設定が正しくありません。初期値に戻すか、値を直してください。", "Flipbook settings are invalid; reset or replace the invalid value." ) );
	}
	// 有効/無効の切替でもシートとクリップ名を保持する。
	bChanged |= TrackFlipbookInputEnd( ImGui::Checkbox( NEditorCulture::Text( "フリップブックを使う", "Enable flipbook" ), &Emitter.Flipbook.bEnabled ), State.Document );
	// .gxsprite候補と任意の相対パスを同じ値へ入力する。
	bChanged |= TrackFlipbookInputEnd( NDebugUI::FileCombo( NEditorCulture::Text( "シート", "Sheet file" ), Emitter.Flipbook.Sheet, State.SheetFiles, NEditorCulture::Text( "（シートを選ぶ）", "(choose sheet)" ) ), State.Document );
	bChanged |= TrackFlipbookInputEnd( NDebugUI::InputString( NEditorCulture::Text( "シートのパス", "Sheet path" ), Emitter.Flipbook.Sheet ), State.Document );
	// 無効・非四角形では未使用assetを読まず、名前の手入力だけを許可する。
	const bool bCanBrowseSheet = Emitter.Flipbook.bEnabled && Emitter.Path.Kind == FEffectPathDefinition::EKind::None;
	if ( bCanBrowseSheet && ImGui::BeginCombo( NEditorCulture::Text( "クリップ", "Clip" ), Emitter.Flipbook.Clip.IsEmpty() ? NEditorCulture::Text( "（最初のクリップ）", "(first clip)" ) : UI_TEXT( Emitter.Flipbook.Clip ) ) )
	{
		if ( ImGui::Selectable( NEditorCulture::Text( "（最初のクリップ）", "(first clip)" ), Emitter.Flipbook.Clip.IsEmpty() ) )
		{
			Emitter.Flipbook.Clip.Empty();
			bChanged = true;
		}
		// 選択中シートの読み込みをパスごとに一度だけ試す。
		CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
		if ( Emitter.Flipbook.Sheet != State.FlipbookSheetCachePath )
		{
			State.FlipbookSheetCachePath = Emitter.Flipbook.Sheet;
			State.bFlipbookSheetLoadAttempted = false;
			State.FlipbookSheetCache.Reset();
		}
		if ( Assets != nullptr && !Emitter.Flipbook.Sheet.IsEmpty() && !State.bFlipbookSheetLoadAttempted )
		{
			State.bFlipbookSheetLoadAttempted = true;
			State.FlipbookSheetCache = Assets->LoadSpriteSheet( Emitter.Flipbook.Sheet, false );
		}
		// 読めたシートだけ定義済みクリップを並べる。
		if ( State.FlipbookSheetCache.IsValid() && State.FlipbookSheetCache->IsReady() )
		{
			const FSpriteSheetDefinition& SheetDefinition = State.FlipbookSheetCache->GetDefinition();
			for ( const FSpriteClip& Clip : SheetDefinition.Clips )
			{
				if ( ImGui::Selectable( UI_TEXT( Clip.Name ), Emitter.Flipbook.Clip == Clip.Name ) )
				{
					Emitter.Flipbook.Clip = Clip.Name;
					bChanged = true;
				}
			}
		}
		ImGui::EndCombo();
	}
	else if ( !bCanBrowseSheet )
	{
		ImGui::TextDisabled( "%s", NEditorCulture::Text( "フリップブック無効", "Flipbook inactive" ) );
	}
	// クリップ一覧が読めない場合も手入力で編集を続けられる。
	bChanged |= TrackFlipbookInputEnd( NDebugUI::InputString( NEditorCulture::Text( "クリップの名前", "Clip name" ), Emitter.Flipbook.Clip ), State.Document );
	// enumの不正値をComboへ渡さず、明示的に修復を促す。
	const bool bValidMode = Emitter.Flipbook.TimeMode == FEffectFlipbookDefinition::ETimeMode::Lifetime || Emitter.Flipbook.TimeMode == FEffectFlipbookDefinition::ETimeMode::Seconds;
	if ( !bValidMode )
	{
		ImGui::TextColored( ImVec4( 1.0f, 0.65f, 0.3f, 1.0f ), "%s", NEditorCulture::Text( "時間の基準が正しくありません。フリップブックを初期値に戻してください。", "Time mode is invalid; reset flipbook to repair it." ) );
	}
	else
	{
		// ImGuiへ渡す時計種別は検証済みの二択。
		int32 TimeMode = Emitter.Flipbook.TimeMode == FEffectFlipbookDefinition::ETimeMode::Seconds ? 1 : 0;
		const char* const TimeModeNames[] = { NEditorCulture::Text( "寿命", "Lifetime" ), NEditorCulture::Text( "秒", "Seconds" ) };
		if ( ImGui::Combo( NEditorCulture::Text( "時間の基準", "Time mode" ), &TimeMode, TimeModeNames, 2 ) )
		{
			Emitter.Flipbook.TimeMode = TimeMode == 1 ? FEffectFlipbookDefinition::ETimeMode::Seconds : FEffectFlipbookDefinition::ETimeMode::Lifetime;
			bChanged = true;
		}
	}
	if ( Emitter.Flipbook.TimeMode == FEffectFlipbookDefinition::ETimeMode::Seconds )
	{
		// 不正なfloatをDragFloatへ渡すとImGuiのassertや破損を招くため入力を止める。
		if ( NMath::IsFinite( Emitter.Flipbook.Speed ) && Emitter.Flipbook.Speed >= 0.0f && Emitter.Flipbook.Speed <= 128.0f )
		{
			bChanged |= TrackFlipbookInputEnd( ImGui::DragFloat( NEditorCulture::Text( "再生の速さ", "Seconds speed" ), &Emitter.Flipbook.Speed, 0.01f, 0.0f, 128.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp ), State.Document );
		}
		else
		{
			ImGui::TextColored( ImVec4( 1.0f, 0.65f, 0.3f, 1.0f ), "%s", NEditorCulture::Text( "再生の速さが正しくありません。フリップブックを初期値に戻してください。", "Seconds speed is invalid; reset flipbook to repair it." ) );
		}
	}
	if ( Emitter.Path.Kind != FEffectPathDefinition::EKind::None )
	{
		ImGui::TextColored( ImVec4( 1.0f, 0.65f, 0.3f, 1.0f ), "%s", NEditorCulture::Text( "フリップブックは四角形の粒子だけに効きます。この描き方では、設定を残したまま使いません。", "Flipbook currently applies to quad particles only; this path keeps the setting but ignores it." ) );
	}
	// enabledで四角形のときだけ資産とクリップを検証する。
	if ( Emitter.Flipbook.bEnabled && Emitter.Path.Kind == FEffectPathDefinition::EKind::None )
	{
		// 一覧の選択やファイル差替え後に明示的に読込をやり直す。
		if ( ImGui::SmallButton( NEditorCulture::Text( "シートを確認し直す", "Recheck flipbook sheet" ) ) )
		{
			State.FlipbookSheetCachePath.Empty();
			State.FlipbookSheetCache.Reset();
			State.bFlipbookSheetLoadAttempted = false;
			State.FlipbookValidationCacheKey = ~0ull;
		}
		// 同じemitter定義を描く間は同期検証結果を再利用する。
		const uint64 ValidationKey = MakeFlipbookValidationKey( State.SelectedEmitter, Emitter.Flipbook );
		if ( State.FlipbookValidationCacheKey != ValidationKey )
		{
			CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
			if ( Assets != nullptr )
			{
				State.FlipbookValidationIssues = NEffectFlipbook::ValidateAssets( Emitter.Flipbook, *Assets );
				State.FlipbookValidationCacheKey = ValidationKey;
			}
		}
		if ( GetAppSubsystem<CAssetSubsystem>() == nullptr )
		{
			ImGui::TextDisabled( "%s", NEditorCulture::Text( "アセットを確認できません。手入力での編集はできます。", "Asset manager unavailable; manual editing remains available." ) );
		}
		else if ( !State.FlipbookValidationIssues.IsEmpty() )
		{
			ImGui::TextColored( ImVec4( 1.0f, 0.65f, 0.3f, 1.0f ), NEditorCulture::Text( "アセットの確認: %s", "Asset check: %s" ), *NDebugUI::GetEffectIssueText( State.FlipbookValidationIssues[0] ) );
		}
		else
		{
			ImGui::TextDisabled( "%s", NEditorCulture::Text( "シート確認済み", "Sheet validated" ) );
		}
	}
	return bChanged;
}
