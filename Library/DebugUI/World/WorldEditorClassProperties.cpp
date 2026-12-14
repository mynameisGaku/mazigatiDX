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
				if ( Field.Default.Name == Name && !Field.bHidden && !Field.bReadOnly )
				{
					return &Field;
				}
			}
		}
		return nullptr;
	}

	// 表示名・宣言名・分類で同じ絞り込みをする。非表示の項目は検索からも除く。
	bool MatchesField( const FWorldClassProperty& Field, const FString& Filter )
	{
		return !Field.bHidden && ( Filter.IsEmpty() || Field.Default.Name.Contains( Filter, ESearchCase::IgnoreCase ) || Field.DisplayName.Contains( Filter, ESearchCase::IgnoreCase ) || Field.Category.Contains( Filter, ESearchCase::IgnoreCase ) );
	}

	// 列挙型は範囲内でも未定義の値を拒否する。範囲外の値を先頭や末尾に変換しない。
	bool NormalizeField( const FWorldClassProperty& Field, FWorldProp& Value )
	{
		if ( !Field.EnumValues.IsEmpty() && ( Value.Type != EWorldPropType::Int || !Field.EnumValues.ContainsByPredicate( [&]( const auto& Option ) { return Option.Value == Value.IntValue; } ) ) )
		{
			return false;
		}
		return NWorldProperty::Normalize( Value, Field.Default.Type, Field.Min, Field.Max );
	}

	// 以前の設定が型変更で読めなくなったときも、保存値を壊さず現在の既定値を表示する。
	FWorldProp ReadValue( const FWorldClassProperty& Field, const FWorldProp* Saved )
	{
		FWorldProp Value = Saved ? *Saved : Field.Default; // 実行時と同じ範囲と精度にする。
		return NormalizeField( Field, Value ) ? Value : Field.Default;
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
		if ( !NormalizeField( *Field, Value ) || !NWorld::IsValidClassProp( Value ) )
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

	// 列挙子の並び順や表示名を変更しても、選択状態は保存した数値で保つ。
	bool DrawEnum( FWorldProp& Value, const FWorldClassProperty& Field )
	{
		const auto Label = []( const auto& Option ) { return Option.DisplayName.IsEmpty() ? *Option.Name : *Option.DisplayName; }; // 表示名は保存に使わない。
		const auto* Current = Field.EnumValues.FindByPredicate( [&]( const auto& Option ) { return Option.Value == Value.IntValue; } ); // 飛び番の列挙値にも対応する。
		bool bChanged = false; // 選び直しだけなら履歴を作らない。
		if ( ImGui::BeginCombo( "##Value", Current ? Label( *Current ) : "" ) )
		{
			for ( const auto& Option : Field.EnumValues )
			{
				ImGui::PushID( *Option.Name );
				if ( ImGui::Selectable( Label( Option ), &Option == Current ) && &Option != Current )
				{
					Value.IntValue = Option.Value;
					bChanged = true;
				}
				ImGui::SetItemTooltip( "%s (%d)", *Option.Name, Option.Value );
				if ( &Option == Current )
				{
					ImGui::SetItemDefaultFocus();
				}
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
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
			if ( !Field.EnumValues.IsEmpty() )
			{
				return DrawEnum( Value, Field );
			}
			int32 Number = static_cast<int32>( Value.IntValue ); // ゲームのメンバーも 32 ビット整数。
			if ( ImGui::DragInt( "##Value", &Number, Field.Step > 0 ? Field.Step : 1.0f, static_cast<int32>( Field.Min ), static_cast<int32>( Field.Max ), "%d", Flags ) )
			{
				Value.IntValue = Number;
				return true;
			}
			return false;
		}
		case EWorldPropType::Float:
		{
			const float32 Step = Field.Step > 0 ? Field.Step : static_cast<float32>( NMath::Min( 0.1, ( Field.Max - Field.Min ) * 0.002 ) ); // 狭い範囲ほど小さく動かす。
			return ImGui::DragScalar( "##Value", ImGuiDataType_Double, &Value.FloatValue, Step, &Field.Min, &Field.Max, "%.6g", Flags );
		}
		case EWorldPropType::Vector3:
			return ImGui::DragFloat3( "##Value", &Value.VectorValue.x, Field.Step > 0 ? Field.Step : 0.01f, 0.0f, 0.0f, "%.5g", ImGuiSliderFlags_NoRoundToFormat );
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
			if ( MatchesField( Field, Filter ) )
			{
				return true;
			}
		}
	}
	return false;
}

void NWorldEditorUI::BuildClassCategories( FWorldClassChoice& Choice )
{
	auto& Groups = Choice.Categories; // メンバーの配列順は登録時のまま保つ。
	Groups.Reset();
	Groups.Emplace();
	for ( int32 Index = 0; Index < Choice.Properties.Num(); ++Index )
	{
		const auto& Field = Choice.Properties[Index]; // 非表示の項目だけを持つ見出しは作らない。
		if ( Field.bHidden )
		{
			continue;
		}
		int32 Parent = 0; // 分類を省略した項目は先頭にまとめる。
		for ( const FString& Label : Field.Category.ParseIntoArray( "|" ) )
		{
			const auto* Child = Groups[Parent].Children.FindByPredicate( [&]( int32 Id ) { return Groups[Id].Label == Label; } ); // 別の親にある同名の分類とは混ぜない。
			if ( Child )
			{
				Parent = *Child;
			}
			else
			{
				const int32 NewId = Groups.Emplace(); // 再確保があっても親を番号で参照する。
				Groups[NewId].Label = Label;
				Groups[Parent].Children.Add( NewId );
				Parent = NewId;
			}
		}
		Groups[Parent].Fields.Add( Index );
	}
}

namespace
{
	// 値と復元ボタンの両方に編集制限を適用する。表示名が同じでも入力の識別には宣言名を使う。
	void DrawPropertyRow( FWorldEditorState& S, const FWorldObject& Object, const FWorldClassChoice& Choice, const FWorldClassProperty& Field )
	{
		const FString& Name = Field.Default.Name; // 型内で一意の保存名。
		const auto* Saved = Object.FindClassProp( Choice.Name, Name ); // 表示中のアクターの値を基準にする。
		FWorldProp Value = ReadValue( Field, Saved ); // 編集を確定するまで文書を書き換えない。
		bool bMixed = false; // 複数選択で値が異なる場合は明記する。
		bool bOverride = false; // 一つでも上書きがあれば初期化できる。
		ForTargets( S, Object, Choice.Name, [&]( const FWorldObject& Target )
		{
			const auto* Other = Target.FindClassProp( Choice.Name, Name ); // 各配置の実際の値を比較する。
			bOverride |= Other != nullptr;
			bMixed |= Target.Id != Object.Id && !NWorld::IsSameClassValue( Value, ReadValue( Field, Other ) );
		} );
		ImGui::PushID( *Name );
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::AlignTextToFramePadding();
		ImGui::Text( "%s%s", bMixed ? "* " : "", Field.DisplayName.IsEmpty() ? *Name : *Field.DisplayName );
		ImGui::SetItemTooltip( "%s.%s%s%s%s", *Choice.Name, *Name, bMixed ? Text( "（複数の値）", " (multiple values)" ) : "", Field.ToolTip.IsEmpty() ? "" : "\n", *Field.ToolTip );
		ImGui::TableNextColumn();
		ImGui::BeginDisabled( Field.bReadOnly );
		ImGui::SetNextItemWidth( -FLT_MIN );
		if ( DrawValue( Value, Field ) )
		{
			NWorldEditorUI::SetClassProperty( S, Object.Id, Choice.Name, Value );
		}
		ImGui::EndDisabled();
		ImGui::TableNextColumn();
		if ( !Field.bReadOnly && bOverride && NWorldEditorUI::DrawResetButton() )
		{
			NWorldEditorUI::ResetClassProperty( S, Object.Id, Choice.Name, Name );
		}
		ImGui::PopID();
	}

	// 絞り込んだときは、子孫にも該当項目がない分類を隠す。
	bool MatchesCategory( const FWorldClassChoice& Choice, const FWorldClassChoice::FCategory& Group, const FString& Filter )
	{
		for ( int32 Index : Group.Fields )
		{
			if ( MatchesField( Choice.Properties[Index], Filter ) )
			{
				return true;
			}
		}
		for ( int32 Id : Group.Children )
		{
			if ( MatchesCategory( Choice, Choice.Categories[Id], Filter ) )
			{
				return true;
			}
		}
		return false;
	}

	// 直下の編集欄と子分類を順に描く。手作業で一覧を組んだ場合はすべて未分類とみなす。
	void DrawCategory( FWorldEditorState& S, const FWorldObject& Object, const FWorldClassChoice& Choice, const FWorldClassChoice::FCategory* Group, bool bShowAll )
	{
		const int32 Count = Group ? Group->Fields.Num() : Choice.Properties.Num(); // 現在の階層で描画する候補。
		if ( Count && ImGui::BeginTable( "##ClassProperties", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable ) )
		{
			ImGui::TableSetupColumn( "##Name", ImGuiTableColumnFlags_WidthStretch, 0.38f );
			ImGui::TableSetupColumn( "##Input", ImGuiTableColumnFlags_WidthStretch, 0.62f );
			ImGui::TableSetupColumn( "##Default", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, ImGui::GetFrameHeight() );
			for ( int32 Row = 0; Row < Count; ++Row )
			{
				const auto& Field = Choice.Properties[Group ? Group->Fields[Row] : Row]; // 登録順は分類内でも保つ。
				if ( !Field.bHidden && ( bShowAll || MatchesField( Field, S.InspectorFilter ) ) )
				{
					DrawPropertyRow( S, Object, Choice, Field );
				}
			}
			ImGui::EndTable();
		}
		if ( !Group )
		{
			return;
		}
		for ( int32 Id : Group->Children )
		{
			const auto& Child = Choice.Categories[Id]; // 検索中だけ展開し、通常時の開閉状態は維持する。
			if ( !bShowAll && !MatchesCategory( Choice, Child, S.InspectorFilter ) )
			{
				continue;
			}
			ImGui::PushID( Id );
			ImGui::PushID( S.InspectorFilter.IsEmpty() ? "Normal" : "Search" );
			if ( ImGui::TreeNodeEx( "##Category", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_Framed, "%s", *Child.Label ) )
			{
				DrawCategory( S, Object, Choice, &Child, bShowAll );
				ImGui::TreePop();
			}
			ImGui::PopID();
			ImGui::PopID();
		}
	}
}

void NWorldEditorUI::DrawClassProperties( FWorldEditorState& S, const FWorldObject& Object, const FWorldClassChoice* Choice, bool bShowAll )
{
	if ( !Choice || Choice->Properties.IsEmpty() )
	{
		return;
	}
	ImGui::PushID( *Choice->Name );
	DrawCategory( S, Object, *Choice, Choice->Categories.IsEmpty() ? nullptr : &Choice->Categories[0], bShowAll );
	ImGui::PopID();
}
