// SPDX-License-Identifier: MIT
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Framework/World/Runtime/WorldProperty.h"

namespace
{
	using NEditorCulture::Text;

	// 登録した型の項目に限って編集する。別の型の同名メンバーには触れない。
	const FWorldClassProperty* FindField( const FWorldEditorState& S, const FWorldObject& Object, const FString& ClassName, const FString& Name )
	{
		const auto* Choice = NWorldEditorUI::FindClassChoice( Object.ActorClass == ClassName ? S.ActorClasses : S.ScriptClasses, ClassName ); // 生成クラスか、追加した部品かを区別する。
		if ( Choice )
		{
			for ( const auto& Field : Choice->Properties )
			{
				if ( Field.Default.Name == Name )
				{
					return &Field;
				}
			}
		}
		return nullptr;
	}

	// 以前の設定が型変更で読めなくなったときも、保存値を壊さず現在の既定値を表示する。
	FWorldProp ReadValue( const FWorldClassProperty& Field, const FWorldProp* Saved )
	{
		FWorldProp Value = Saved ? *Saved : Field.Default; // 実行時と同じ範囲と精度にする。
		return NWorldProperty::Normalize( Value, Field.Default.Type, Field.Min, Field.Max ) ? Value : Field.Default;
	}

	// 固定中は表示中の一体、それ以外は該当するクラスを持つ選択だけを処理する。
	template<typename TVisit>
	void ForTargets( const FWorldEditorState& S, const FWorldObject& Object, const FString& ClassName, TVisit Visit )
	{
		const auto& Selected = S.Session.GetSelection(); // 選択外からの単体操作にも対応する。
		const bool bActor = Object.ActorClass == ClassName; // スクリプトと生成クラスを混在させない。
		if ( !bActor && !Object.Scripts.Contains( ClassName ) )
		{
			return;
		}
		if ( S.PinnedObject != WorldNoId || Selected.Num() < 2 || !Selected.Contains( Object.Id ) )
		{
			Visit( Object );
			return;
		}
		for ( int32 Target : Selected )
		{
			const auto* Other = S.Session.Document.Get().FindObject( Target ); // 削除済みのアクターは無視する。
			if ( Other && ( bActor ? Other->ActorClass == ClassName : Other->Scripts.Contains( ClassName ) ) )
			{
				Visit( *Other );
			}
		}
	}

	// 連続したドラッグは全対象で一度の履歴にまとめる。既定値に戻すと上書きも消す。
	bool ApplyProperty( FWorldEditorState& S, int32 Id, const FString& ClassName, const FString& Name, const FWorldProp* Input )
	{
		auto& Document = S.Session.Document; // 値が変わるまで履歴を作らない。
		const auto* Object = Document.Get().FindObject( Id ); // 詳細パネルで表示している対象。
		const auto* Field = Object ? FindField( S, *Object, ClassName, Name ) : nullptr; // 未公開の名前は編集不可。
		if ( !Field )
		{
			return false;
		}
		FWorldProp Value = Input ? *Input : Field->Default; // 入力元が保存値を指す場合も編集前にコピーする。
		if ( !NWorldProperty::Normalize( Value, Field->Default.Type, Field->Min, Field->Max ) || !NWorld::IsValidClassProp( Value ) )
		{
			return false;
		}
		const bool bClear = !Input || NWorld::IsSameClassValue( Value, ReadValue( *Field, nullptr ) ); // 次回から C++ の既定値の変更に追従する。
		const FString Key = FString::Printf( "Class.%d.%s.%s", Id, *ClassName, *Value.Name ); // 別の項目と履歴を共有しない。
		bool bChanged = false; // 一つ以上の対象に変更があったか。
		ForTargets( S, *Object, ClassName, [&]( const FWorldObject& Target )
		{
			const auto* Current = Target.FindClassProp( ClassName, Value.Name ); // 変更前の上書きだけを見る。
			if ( bClear ? !Current : Current && NWorld::IsSameClassValue( *Current, Value ) )
			{
				return;
			}
			auto* Edited = NWorldEdit::EditObject( Document, Target.Id, *Key ); // 同じキーで複数の変更をまとめる。
			bChanged |= bClear ? Edited->RemoveClassProp( ClassName, Value.Name ) : Edited->SetClassProp( ClassName, Value );
		} );
		return bChanged;
	}

	// マウス操作と直接入力の両方をクラスで指定した範囲に収める。
	bool DrawValue( FWorldProp& Value, const FWorldClassProperty& Field )
	{
		constexpr ImGuiSliderFlags Flags = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat; // カメラ感度などの細かな値を残す。
		switch ( Value.Type )
		{
		case EWorldPropType::Bool:
			return ImGui::Checkbox( "##Value", &Value.bValue );
		case EWorldPropType::Int:
		{
			int32 Number = static_cast<int32>( Value.IntValue ); // ゲームのメンバーも 32 ビット整数。
			if ( ImGui::DragInt( "##Value", &Number, 1.0f, static_cast<int32>( Field.Min ), static_cast<int32>( Field.Max ), "%d", Flags ) )
			{
				Value.IntValue = Number;
				return true;
			}
			return false;
		}
		case EWorldPropType::Float:
		{
			const float32 Step = static_cast<float32>( NMath::Min( 0.1, ( Field.Max - Field.Min ) * 0.002 ) ); // 狭い範囲ほど小さく動かす。
			return ImGui::DragScalar( "##Value", ImGuiDataType_Double, &Value.FloatValue, Step, &Field.Min, &Field.Max, "%.6g", Flags );
		}
		case EWorldPropType::Vector3:
			return ImGui::DragFloat3( "##Value", &Value.VectorValue.x, 0.01f, 0.0f, 0.0f, "%.5g", ImGuiSliderFlags_NoRoundToFormat );
		default:
			return false;
		}
	}
}

bool NWorldEditorUI::SetClassProperty( FWorldEditorState& S, int32 Id, const FString& ClassName, const FWorldProp& Value )
{
	return ApplyProperty( S, Id, ClassName, Value.Name, &Value );
}

bool NWorldEditorUI::ResetClassProperty( FWorldEditorState& S, int32 Id, const FString& ClassName, const FString& Name )
{
	S.Session.Document.EndEditSession();
	return ApplyProperty( S, Id, ClassName, Name, nullptr );
}

bool NWorldEditorUI::MatchesClassProperty( const FWorldClassChoice* Choice, const FString& Filter )
{
	if ( Choice )
	{
		for ( const auto& Field : Choice->Properties )
		{
			if ( Field.Default.Name.Contains( Filter, ESearchCase::IgnoreCase ) )
			{
				return true;
			}
		}
	}
	return false;
}

void NWorldEditorUI::DrawClassProperties( FWorldEditorState& S, const FWorldObject& Object, const FWorldClassChoice* Choice, bool bShowAll )
{
	if ( !Choice || Choice->Properties.IsEmpty() )
	{
		return;
	}
	ImGui::PushID( *Choice->Name );
	if ( ImGui::BeginTable( "##ClassProperties", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable ) )
	{
		ImGui::TableSetupColumn( "##Name", ImGuiTableColumnFlags_WidthStretch, 0.38f );
		ImGui::TableSetupColumn( "##Input", ImGuiTableColumnFlags_WidthStretch, 0.62f );
		ImGui::TableSetupColumn( "##Default", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, ImGui::GetFrameHeight() );
		for ( const auto& Field : Choice->Properties )
		{
			const FString& Name = Field.Default.Name; // C++ のメンバー名で直接検索できる。
			if ( !bShowAll && !Name.Contains( S.InspectorFilter, ESearchCase::IgnoreCase ) )
			{
				continue;
			}
			const auto* Saved = Object.FindClassProp( Choice->Name, Name ); // 表示中のアクターの値を基準にする。
			FWorldProp Value = ReadValue( Field, Saved ); // 編集を確定するまで文書を書き換えない。
			bool bMixed = false; // 複数選択で値が異なる場合は明記する。
			bool bOverride = false; // 一つでも上書きがあれば初期化できる。
			ForTargets( S, Object, Choice->Name, [&]( const FWorldObject& Target )
			{
				const auto* Other = Target.FindClassProp( Choice->Name, Name ); // 各配置の実際の値を比較する。
				bOverride |= Other != nullptr;
				bMixed |= Target.Id != Object.Id && !NWorld::IsSameClassValue( Value, ReadValue( Field, Other ) );
			} );
			ImGui::PushID( *Name );
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::AlignTextToFramePadding();
			ImGui::Text( "%s%s", bMixed ? "* " : "", *Name );
			ImGui::SetItemTooltip( "%s.%s%s", *Choice->Name, *Name, bMixed ? Text( "（複数の値）", " (multiple values)" ) : "" );
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth( -FLT_MIN );
			if ( DrawValue( Value, Field ) )
			{
				SetClassProperty( S, Object.Id, Choice->Name, Value );
			}
			ImGui::TableNextColumn();
			if ( bOverride && DrawResetButton() )
			{
				ResetClassProperty( S, Object.Id, Choice->Name, Name );
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	ImGui::PopID();
}
