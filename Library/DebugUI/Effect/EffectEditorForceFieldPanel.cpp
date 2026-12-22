// SPDX-License-Identifier: MIT
#include "EffectEditorInternal.h"


#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Framework/Effect/Definition/EffectForceFieldDefinition.h"

namespace
{
	// 終了した数値入力の通知を呼び出し側の既存値へ加える。
	bool TrackForceFieldInputEnd( bool bChanged, bool& bInputEnded )
	{
		bInputEnded |= ImGui::IsItemDeactivatedAfterEdit();
		return bChanged;
	}

	// 数値入力へ渡せる力場保存値かを、全成分について調べる。
	bool IsFiniteForceField( const FEffectForceFieldDefinition& Field )
	{
		return NMath::IsFinite( Field.Acceleration.x ) && NMath::IsFinite( Field.Acceleration.y ) && NMath::IsFinite( Field.Acceleration.z ) && NMath::IsFinite( Field.Position.x ) && NMath::IsFinite( Field.Position.y ) && NMath::IsFinite( Field.Position.z ) && NMath::IsFinite( Field.Axis.x ) && NMath::IsFinite( Field.Axis.y ) && NMath::IsFinite( Field.Axis.z ) && NMath::IsFinite( Field.Radius ) && NMath::IsFinite( Field.Strength ) && NMath::IsFinite( Field.Frequency ) && NMath::IsFinite( Field.ScrollSpeed );
	}

	// 回転軸として使える有限の非ゼロベクトルかを、二乗和のoverflowを避けて調べる。
	bool IsUsableForceFieldAxis( const FVector3& Axis )
	{
		// 各成分をdoubleへ広げた長さの二乗。
		const double LengthSquared = static_cast<double>( Axis.x ) * Axis.x + static_cast<double>( Axis.y ) * Axis.y + static_cast<double>( Axis.z ) * Axis.z;
		return NMath::IsFinite( LengthSquared ) && LengthSquared >= 1.0e-12;
	}

	// Comboの表示順。FEffectForceFieldDefinition::EKindの宣言順と1対1にする。
	constexpr FEffectForceFieldDefinition::EKind ForceFieldKindOrder[] = { FEffectForceFieldDefinition::EKind::Uniform, FEffectForceFieldDefinition::EKind::Radial, FEffectForceFieldDefinition::EKind::Vortex, FEffectForceFieldDefinition::EKind::Turbulence };
	// Comboの項目数。
	constexpr int32 ForceFieldKindCount = static_cast<int32>( sizeof( ForceFieldKindOrder ) / sizeof( ForceFieldKindOrder[0] ) );

}

// 力場の一覧と保存値を編集する。戻り値はコピーの保存値変更、通知値は既存のtrueを保持する。
bool NEffectEditorUI::DrawForceFieldPanel( FEffectEditorState& State, FParticleEmitterDefinition& Emitter, bool& bInputEnded, bool& bStructureChanged )
{
	// 保存値を変更したか。
	bool bChanged = false;
	// 文書に保存しない表示設定の作業コピー。
	bool bShowGuides = State.bShowForceFieldGuides;
	ImGui::SeparatorText( NEditorCulture::Text( "力場", "Force fields" ) );
	if ( ImGui::Checkbox( NEditorCulture::Text( "力場の目印を表示", "Show force field guides" ), &bShowGuides ) )
	{
		State.bShowForceFieldGuides = bShowGuides;
	}

	// コピーに含まれる力場の個数。
	const int32 FieldCount = Emitter.ForceFields.Num();
	State.SelectedForceField = FieldCount > 0 ? NMath::Clamp( State.SelectedForceField, 0, FieldCount - 1 ) : 0;
	// 前frameの構造操作で必要になったfocus復旧要求。
	const bool bRestoreForceFieldFocus = State.bForceFieldFocusPending;
	// 選択中のインデックスが現在のコピーにあるか。
	const bool bHasSelection = Emitter.ForceFields.IsValidIndex( State.SelectedForceField );
	// 新規作成と複製を止める上限判定。
	const bool bAtLimit = FieldCount >= FEffectForceFieldDefinition::MaxFields;
	// 各toolbar操作が選ばれたか。
	bool bAdd = false;
	bool bDuplicate = false;
	bool bDelete = false;
	bool bMoveUp = false;
	bool bMoveDown = false;
	bool bReset = false;

	ImGui::BeginDisabled( bAtLimit );
	if ( bRestoreForceFieldFocus && !bHasSelection )
	{
		ImGui::SetKeyboardFocusHere();
		State.bForceFieldFocusPending = false;
	}
	if ( ImGui::Button( NEditorCulture::Text( "追加##ForceFieldAdd", "Add##ForceFieldAdd" ) ) )
	{
		bAdd = true;
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( !bHasSelection || bAtLimit );
	if ( ImGui::Button( NEditorCulture::Text( "複製##ForceFieldDuplicate", "Duplicate##ForceFieldDuplicate" ) ) )
	{
		bDuplicate = true;
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( !bHasSelection );
	if ( ImGui::Button( NEditorCulture::Text( "削除##ForceFieldDelete", "Delete##ForceFieldDelete" ) ) )
	{
		bDelete = true;
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( !bHasSelection || State.SelectedForceField <= 0 );
	if ( ImGui::Button( NEditorCulture::Text( "上へ##ForceFieldUp", "Up##ForceFieldUp" ) ) )
	{
		bMoveUp = true;
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( !bHasSelection || State.SelectedForceField >= FieldCount - 1 );
	if ( ImGui::Button( NEditorCulture::Text( "下へ##ForceFieldDown", "Down##ForceFieldDown" ) ) )
	{
		bMoveDown = true;
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( !bHasSelection );
	if ( ImGui::Button( NEditorCulture::Text( "初期値に戻す##ForceFieldReset", "Reset##ForceFieldReset" ) ) )
	{
		bReset = true;
	}
	ImGui::EndDisabled();

	// 次frameに選択行へ戻す必要がある配列操作。
	const bool bStructuralOperation = bAdd || bDuplicate || bDelete || bMoveUp || bMoveDown;
	if ( bAdd || bDuplicate || bDelete || bMoveUp || bMoveDown || bReset )
	{
		bInputEnded = true;
		bStructureChanged |= bStructuralOperation;
		if ( bStructuralOperation )
		{
			State.bForceFieldFocusPending = true;
		}
		State.Document.EndEditSession();
	}
	if ( bAdd )
	{
		// 追加する既定の一様場。
		FEffectForceFieldDefinition Field;
		Field.Acceleration = FVector3( 1.0f, 0.0f, 0.0f );
		Emitter.ForceFields.Add( Field );
		State.SelectedForceField = Emitter.ForceFields.Num() - 1;
		bChanged = true;
	}
	else if ( bDuplicate )
	{
		Emitter.ForceFields.Insert( Emitter.ForceFields[State.SelectedForceField], State.SelectedForceField + 1 );
		++State.SelectedForceField;
		bChanged = true;
	}
	else if ( bDelete )
	{
		Emitter.ForceFields.RemoveAt( State.SelectedForceField );
		State.SelectedForceField = Emitter.ForceFields.IsEmpty() ? 0 : NMath::Min( State.SelectedForceField, Emitter.ForceFields.Num() - 1 );
		bChanged = true;
	}
	else if ( bMoveUp )
	{
		Emitter.ForceFields.Swap( State.SelectedForceField, State.SelectedForceField - 1 );
		--State.SelectedForceField;
		bChanged = true;
	}
	else if ( bMoveDown )
	{
		Emitter.ForceFields.Swap( State.SelectedForceField, State.SelectedForceField + 1 );
		++State.SelectedForceField;
		bChanged = true;
	}
	else if ( bReset )
	{
		Emitter.ForceFields[State.SelectedForceField] = FEffectForceFieldDefinition{};
		bChanged = true;
	}

	if ( Emitter.ForceFields.IsEmpty() )
	{
		ImGui::TextDisabled( "%s", NEditorCulture::Text( "力場はありません", "No force fields" ) );
	}
	else
	{
		// 選択と順序を操作する一覧のインデックス。
		for ( int32 Index = 0; Index < Emitter.ForceFields.Num(); ++Index )
		{
			ImGui::PushID( Index );
			// 現在選択されている一覧行。
			const bool bSelected = State.SelectedForceField == Index;
			if ( bRestoreForceFieldFocus && !bStructuralOperation && bSelected )
			{
				ImGui::SetKeyboardFocusHere();
				State.bForceFieldFocusPending = false;
			}
			if ( ImGui::Selectable( FString::Printf( NEditorCulture::Text( "力場 %d", "Force field %d" ), Index + 1 ).GetData(), bSelected ) )
			{
				State.SelectedForceField = Index;
			}
			ImGui::PopID();
		}
	}

	if ( Emitter.ForceFields.IsValidIndex( State.SelectedForceField ) )
	{
		// 表示・編集する保存値。
		FEffectForceFieldDefinition& Field = Emitter.ForceFields[State.SelectedForceField];
		// 数値widgetへ渡す前に、保存型のすべての問題を確認する。
		const TArray<FString> Issues = Field.Validate();
		if ( !Issues.IsEmpty() )
		{
			for ( const FString& Issue : Issues )
			{
				ImGui::TextWrapped( "%s", UI_TEXT( Issue ) );
			}
			ImGui::TextDisabled( "%s", NEditorCulture::Text( "力場全体を初期値に戻すまで、数値は編集できません。", "Numeric controls are hidden until the whole field is reset." ) );
		}
		else if ( !IsFiniteForceField( Field ) )
		{
			ImGui::TextWrapped( "%s", NEditorCulture::Text( "力場の値に有限でない数値があります。力場全体を初期値に戻してください。", "The force field has non-finite values. Reset the whole field." ) );
		}
		else
		{
			bChanged |= TrackForceFieldInputEnd( ImGui::Checkbox( NEditorCulture::Text( "力場を使う##ForceFieldEnabled", "Enable force field##ForceFieldEnabled" ), &Field.bEnabled ), bInputEnded );
			// Comboで一時的に選ぶ種類の番号。表示できない種類は検証で止まるため、ここでは4種のどれかになる。
			int32 Kind = 0;
			// Comboに表示する種類名。ForceFieldKindOrderと同じ順に並べる。
			const char* const ForceFieldKindNames[] = { NEditorCulture::Text( "一様", "Uniform" ), NEditorCulture::Text( "放射", "Radial" ), NEditorCulture::Text( "渦", "Vortex" ), NEditorCulture::Text( "乱れ", "Turbulence" ) };
			for ( int32 KindIndex = 0; KindIndex < ForceFieldKindCount; ++KindIndex )
			{
				if ( ForceFieldKindOrder[KindIndex] == Field.Kind )
				{
					Kind = KindIndex;
				}
			}
			if ( TrackForceFieldInputEnd( ImGui::Combo( NEditorCulture::Text( "種類##ForceFieldKind", "Kind##ForceFieldKind" ), &Kind, ForceFieldKindNames, ForceFieldKindCount ), bInputEnded ) )
			{
				Field.Kind = ForceFieldKindOrder[NMath::Clamp( Kind, 0, ForceFieldKindCount - 1 )];
				bChanged = true;
			}
			bChanged |= TrackForceFieldInputEnd( ImGui::Checkbox( NEditorCulture::Text( "エミッターに付いていく##ForceFieldFollowEmitter", "Follow emitter##ForceFieldFollowEmitter" ), &Field.bFollowEmitter ), bInputEnded );
			bChanged |= TrackForceFieldInputEnd( ImGui::DragFloat3( NEditorCulture::Text( "加速度 (m/s2)##ForceFieldAcceleration", "Acceleration (m/s2)##ForceFieldAcceleration" ), &Field.Acceleration.x, 0.01f, -FEffectForceFieldDefinition::MaxMagnitude, FEffectForceFieldDefinition::MaxMagnitude, "%.3f", ImGuiSliderFlags_AlwaysClamp ), bInputEnded );
			bChanged |= TrackForceFieldInputEnd( ImGui::DragFloat3( NEditorCulture::Text( "中心 (m)##ForceFieldPosition", "World center (m)##ForceFieldPosition" ), &Field.Position.x, 0.01f, -FEffectForceFieldDefinition::MaxMagnitude, FEffectForceFieldDefinition::MaxMagnitude, "%.3f", ImGuiSliderFlags_AlwaysClamp ), bInputEnded );
			// 回転軸の編集コピー。全成分がゼロになる入力は保存へ反映しない。
			FVector3 EditedAxis = Field.Axis;
			// 回転軸の入力があったか。
			const bool bAxisEdited = ImGui::DragFloat3( NEditorCulture::Text( "軸##ForceFieldAxis", "Axis##ForceFieldAxis" ), &EditedAxis.x, 0.01f, -FEffectForceFieldDefinition::MaxMagnitude, FEffectForceFieldDefinition::MaxMagnitude, "%.3f", ImGuiSliderFlags_AlwaysClamp );
			// 使える軸だけを保存へ反映する。
			const bool bAxisChanged = bAxisEdited && IsUsableForceFieldAxis( EditedAxis );
			if ( bAxisChanged )
			{
				Field.Axis = EditedAxis;
			}
			bChanged |= TrackForceFieldInputEnd( bAxisChanged, bInputEnded );
			bChanged |= TrackForceFieldInputEnd( ImGui::DragFloat( NEditorCulture::Text( "半径 (m)##ForceFieldRadius", "Radius (m)##ForceFieldRadius" ), &Field.Radius, 0.01f, 0.001f, FEffectForceFieldDefinition::MaxMagnitude, "%.3f", ImGuiSliderFlags_AlwaysClamp ), bInputEnded );
			bChanged |= TrackForceFieldInputEnd( ImGui::DragFloat( NEditorCulture::Text( "強さ (m/s2)##ForceFieldStrength", "Strength (m/s2)##ForceFieldStrength" ), &Field.Strength, 0.01f, -FEffectForceFieldDefinition::MaxMagnitude, FEffectForceFieldDefinition::MaxMagnitude, "%.3f", ImGuiSliderFlags_AlwaysClamp ), bInputEnded );
			bChanged |= TrackForceFieldInputEnd( ImGui::DragFloat( NEditorCulture::Text( "細かさ (rad/m)##ForceFieldFrequency", "Frequency (rad/m)##ForceFieldFrequency" ), &Field.Frequency, 0.01f, 0.001f, FEffectForceFieldDefinition::MaxMagnitude, "%.3f", ImGuiSliderFlags_AlwaysClamp ), bInputEnded );
			bChanged |= TrackForceFieldInputEnd( ImGui::DragFloat( NEditorCulture::Text( "流れ (rad/s)##ForceFieldScrollSpeed", "Scroll speed (rad/s)##ForceFieldScrollSpeed" ), &Field.ScrollSpeed, 0.01f, -FEffectForceFieldDefinition::MaxMagnitude, FEffectForceFieldDefinition::MaxMagnitude, "%.3f", ImGuiSliderFlags_AlwaysClamp ), bInputEnded );
		}
	}

	return bChanged;
}
