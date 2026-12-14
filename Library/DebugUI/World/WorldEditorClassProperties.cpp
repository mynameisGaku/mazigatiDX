// SPDX-License-Identifier: MIT
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/World/Runtime/WorldProperty.h"
#include "Library/Platform/System/FileSystem.h"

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
		return NWorldProperty::Normalize( Value, Field.Default.Type, Field.Min, Field.Max, Field.AssetType );
	}

	// 以前の設定が型変更で読めなくなったときも、保存値を壊さず現在の既定値を表示する。
	FWorldProp ReadValue( const FWorldClassProperty& Field, const FWorldProp* Saved )
	{
		FWorldProp Value = Saved ? *Saved : Field.Default; // 実行時と同じ範囲と精度にする。
		Value.Name = Field.Default.Name;
		return NormalizeField( Field, Value ) ? Value : Field.Default;
	}

	// 旧配置の単独の半径は、球の部品を持ち、独立した同名の項目を宣言していないときだけ引き継ぐ。
	bool UsesLegacyRadius( const FWorldClassChoice& Choice, const FWorldClassProperty& Field )
	{
		return Field.DeclaringStruct == "FSphereCollider" && Field.Default.Name == "Collision.Radius" && !Choice.Properties.ContainsByPredicate( []( const FWorldClassProperty& Other ) { return Other.Default.Name == "Radius"; } );
	}

	// 新しい階層名が既に保存されていればそちらを使う。参照時には元のワールドを変更しない。
	const FWorldProp* FindSavedValue( const FWorldObject& Object, const FWorldClassChoice& Choice, const FWorldClassProperty& Field )
	{
		const auto* Saved = Object.FindClassProp( Choice.Name, Field.Default.Name ); // 宣言中の項目に対応する配置値。
		return !Saved && UsesLegacyRadius( Choice, Field ) ? Object.FindClassProp( Choice.Name, "Radius" ) : Saved;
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
		const auto* Choice = NWorldEditorUI::FindClassChoice( Object->ActorClass == ClassName ? S.ActorClasses : S.ScriptClasses, ClassName ); // 同名の旧項目を消してよいかを宣言から確認する。
		const bool bLegacy = Choice && UsesLegacyRadius( *Choice, *Field ); // 最初に編集したときだけ古い名前を更新する。
		const bool bClear = !Input || NWorld::IsSameClassValue( Value, ReadValue( *Field, nullptr ) ); // 次回から C++ の既定値の変更に追従する。
		const FString Key = FString::Printf( "Class.%d.%s.%s", Id, *ClassName, *Value.Name ); // 別の項目と履歴を共有しない。
		bool bChanged = false; // 一つ以上の対象に変更があったか。
		ForTargets( S, *Object, ClassName, [&]( const FWorldObject& Target )
		{
			const auto* Current = Choice ? FindSavedValue( Target, *Choice, *Field ) : nullptr; // 変更前の上書きだけを見る。
			if ( bClear ? !Current : Current && NWorld::IsSameClassValue( *Current, Value ) )
			{
				return;
			}
			auto* Edited = NWorldEdit::EditObject( Document, Target.Id, *Key ); // 同じキーで複数の変更をまとめる。
			if ( bLegacy )
			{
				bChanged |= Edited->RemoveClassProp( ClassName, "Radius" );
			}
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

	// モデルなどの候補は標準の詳細欄と共有する。他の種類も同じ再走査まで再利用する。
	const TArray<FString>& FindAssetFiles( FWorldEditorState& S, const FString& Type )
	{
		if ( Type == "Model" )
		{
			return S.ModelFiles;
		}
		if ( Type == "Texture" )
		{
			return S.TextureFiles;
		}
		if ( Type == "Sound" )
		{
			return S.SoundFiles;
		}
		if ( Type == "World" )
		{
			return S.WorldFiles;
		}
		if ( Type == "Effect" )
		{
			return S.EffectFiles;
		}
		if ( Type == "ModelAnimation" )
		{
			return S.AnimationFiles;
		}
		if ( const auto* Cached = S.ClassAssetFiles.Find( Type ) )
		{
			return *Cached;
		}
		auto& Files = S.ClassAssetFiles.FindOrAdd( Type ); // 参照された種類だけを列挙する。
		const auto& Extensions = NWorldProperty::GetAssetExtensions( Type ); // 未対応の種類なら空。
		if ( CAssetSubsystem* Assets = NWorldEditorUI::GetAssets(); Assets && !Extensions.IsEmpty() )
		{
			Files = NFileSystem::ListFilesRecursive( Assets->GetRootDirectory(), Extensions );
		}
		return Files;
	}

	// 解像度と文字サイズに合わせて、選択の割り当ては左矢印、参照先の表示は虫眼鏡で描く。
	bool DrawAssetButton( bool bBrowse, bool bEnabled )
	{
		const float32 Size = ImGui::GetFrameHeight(); // 一覧と同じ高さの正方形。
		ImGui::BeginDisabled( !bEnabled );
		const bool bPressed = ImGui::Button( bBrowse ? "##BrowseAsset" : "##UseSelected", ImVec2( Size, Size ) ); // 他のメンバーとは行の ID で区別する。
		const ImVec2 Origin = ImGui::GetItemRectMin(); // 左上を基準にしたボタン内の座標。
		const auto Point = [&]( float32 X, float32 Y ) { return ImVec2( Origin.x + X * Size, Origin.y + Y * Size ); }; // 大きさに比率を掛ける。
		const ImU32 Color = ImGui::GetColorU32( ImGuiCol_Text ); // 無効時はアイコンも薄くする。
		auto* Draw = ImGui::GetWindowDrawList(); // フォントに含まれない記号も表示する。
		if ( bBrowse )
		{
			Draw->AddCircle( Point( 0.43f, 0.43f ), Size * 0.20f, Color, 0, 1.5f );
			Draw->AddLine( Point( 0.58f, 0.58f ), Point( 0.78f, 0.78f ), Color, 2.0f );
		}
		else
		{
			Draw->AddLine( Point( 0.22f, 0.50f ), Point( 0.78f, 0.50f ), Color, 1.5f );
			Draw->AddLine( Point( 0.22f, 0.50f ), Point( 0.45f, 0.27f ), Color, 1.5f );
			Draw->AddLine( Point( 0.22f, 0.50f ), Point( 0.45f, 0.73f ), Color, 1.5f );
		}
		ImGui::EndDisabled();
		if ( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
		{
			ImGui::SetTooltip( "%s", bBrowse ? Text( "コンテンツブラウザーで探す", "Browse to Asset" ) : Text( "選択したアセットを使用", "Use Selected Asset" ) );
		}
		return bPressed;
	}

	// 一覧、ブラウザーの選択、ドロップで同じ種類の検査を行う。
	bool DrawAsset( FWorldEditorState& S, FWorldProp& Value, const FWorldClassProperty& Field )
	{
		const auto& Files = FindAssetFiles( S, Field.AssetType ); // 一覧の古い項目は確定時に再検査する。
		const float32 Gap = ImGui::GetStyle().ItemInnerSpacing.x; // 一覧とアイコンの間隔。
		const float32 Width = ImGui::GetContentRegionAvail().x - 2.0f * ( ImGui::GetFrameHeight() + Gap ); // ボタン 2 個を除いた横幅。
		const bool bInline = Width >= 2.0f * ImGui::GetFrameHeight(); // 幅が狭い場合はボタンだけ次の行に送る。
		ImGui::BeginDisabled( Field.bReadOnly );
		ImGui::SetNextItemWidth( bInline ? Width : -FLT_MIN );
		bool bChanged = NDebugUI::FileCombo( "##Asset", Value.StringValue, Files, Text( "なし", "None" ), true ); // 空と既定値への初期化を区別する。
		ImGui::SetItemTooltip( "%s\n%s", *Field.AssetType, *Value.StringValue );
		if ( !Field.bReadOnly && ImGui::BeginDragDropTarget() )
		{
			const auto* Payload = ImGui::GetDragDropPayload(); // 型が違う場合はドロップ可能な枠を出さない。
			if ( Payload && Payload->IsDataType( NWorldEditorUI::AssetPayloadType ) && Payload->Data && Payload->DataSize > 1 )
			{
				const char* Data = static_cast<const char*>( Payload->Data ); // ブラウザーが渡した終端付きの相対パス。
				FWorldProp Candidate = FWorldProp::MakeAsset( Value.Name, FString( Data, Payload->DataSize - 1 ) ); // 実際に落とす前には文書を編集しない。
				if ( Data[Payload->DataSize - 1] == 0 && NormalizeField( Field, Candidate ) )
				{
					if ( ImGui::AcceptDragDropPayload( NWorldEditorUI::AssetPayloadType ) )
					{
						Value.StringValue = MoveTemp( Candidate.StringValue );
						bChanged = true;
					}
				}
				else
				{
					ImGui::SetTooltip( "%s", *Field.AssetType );
				}
			}
			ImGui::EndDragDropTarget();
		}
		if ( bInline )
		{
			ImGui::SameLine( 0, Gap );
		}
		const auto& Extensions = NWorldProperty::GetAssetExtensions( Field.AssetType ); // 選択が別の種類なら割り当てボタンを無効にする。
		if ( DrawAssetButton( false, Extensions.ContainsByPredicate( [&]( const auto& Extension ) { return S.BrowserSelection.EndsWith( Extension, ESearchCase::IgnoreCase ); } ) ) )
		{
			Value.StringValue = S.BrowserSelection;
			bChanged = true;
		}
		ImGui::EndDisabled();
		const bool bMissing = !Value.StringValue.IsEmpty() && S.AssetInfo.IsValid() && !S.AssetInfo->Exists( Value.StringValue ); // 参照切れは消さず差し替えを可能にする。
		ImGui::SameLine( 0, Gap );
		if ( DrawAssetButton( true, !Value.StringValue.IsEmpty() && !bMissing && !Value.StringValue.StartsWith( "Engine:/" ) ) )
		{
			S.RequestedBrowserAsset = Value.StringValue;
		}
		if ( bChanged && ( !NormalizeField( Field, Value ) || bMissing ) )
		{
			NWorldEditorUI::SetStatus( S, FString::Printf( Text( "選択できません (%s): %s", "Cannot assign %s: %s" ), *Field.AssetType, *Value.StringValue ), true );
			return false;
		}
		if ( bMissing )
		{
			ImGui::TextColored( ImVec4( 1.0f, 0.5f, 0.4f, 1.0f ), Text( "未検出：%s", "Missing: %s" ), *Value.StringValue );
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

void NWorldEditorUI::AppendClassColliders( const FWorldEditorState& S, const FWorldObject& Object, const FTransform& Transform, TArray<FEditorShape>& Shapes )
{
	// 親から継承した項目も配置された派生クラスの名前で保存される。
	const auto Append = [&]( const TArray<FWorldClassChoice>& Classes, const FString& Name )
	{
		const auto* Class = FindClassChoice( Classes, Name ); // ゲームのコードや剛体を編集時に作らない。
		if ( !Class )
		{
			return;
		}
		for ( const auto& Field : Class->Properties )
		{
			if ( Field.DeclaringStruct != "FSphereCollider" || Field.Default.Type != EWorldPropType::Float || !Field.Default.Name.EndsWith( ".Radius" ) )
			{
				continue;
			}
			const FWorldProp Value = ReadValue( Field, FindSavedValue( Object, *Class, Field ) ); // 詳細欄と同じ既定値・範囲で解決する。
			FWorldCollider Sphere; // 物理ボールと同じ標準の球に変換し、親の拡大を一度だけ適用する。
			Sphere.Shape = EWorldColliderShape::Sphere;
			Sphere.Radius = static_cast<float32>( Value.FloatValue );
			auto Shape = NWorldEditor::MakeColliderShape( Sphere, Transform ); // 配置に記録された静的メッシュを再参照しない。
			Shape.bClassCollider = true;
			Shapes.Add( Shape );
		}
	};
	if ( !Object.ActorClass.IsEmpty() )
	{
		Append( S.ActorClasses, Object.ActorClass );
	}
	for ( const auto& Script : Object.Scripts )
	{
		Append( S.ScriptClasses, Script );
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
		const auto* Saved = FindSavedValue( Object, Choice, Field ); // 表示中のアクターの値を基準にする。
		FWorldProp Value = ReadValue( Field, Saved ); // 編集を確定するまで文書を書き換えない。
		bool bMixed = false; // 複数選択で値が異なる場合は明記する。
		bool bOverride = false; // 一つでも上書きがあれば初期化できる。
		ForTargets( S, Object, Choice.Name, [&]( const FWorldObject& Target )
		{
			const auto* Other = FindSavedValue( Target, Choice, Field ); // 各配置の実際の値を比較する。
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
		const bool bOverridden = Field.DeclaringStruct == "FSphereCollider" && Object.Collider && Object.Collider->bSimulatePhysics; // 配置に明示した動的な形を優先している間は、球の値を保持する。
		ImGui::BeginDisabled( ( Field.bReadOnly && Value.Type != EWorldPropType::Asset ) || bOverridden ); // 読み取り専用の参照も虫眼鏡で確認できる。
		ImGui::SetNextItemWidth( -FLT_MIN );
		if ( Value.Type == EWorldPropType::Asset ? DrawAsset( S, Value, Field ) : DrawValue( Value, Field ) )
		{
			NWorldEditorUI::SetClassProperty( S, Object.Id, Choice.Name, Value );
		}
		ImGui::EndDisabled();
		ImGui::TableNextColumn();
		if ( !Field.bReadOnly && !bOverridden && bOverride && NWorldEditorUI::DrawResetButton() )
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

void NWorldEditorUI::DrawClassColliderProperties( FWorldEditorState& S, const FWorldObject& Object )
{
	// 通常のクラス設定と同じ入力・範囲制限・複数編集・初期値への復元を使う。
	const auto Draw = [&]( const FWorldClassChoice* Choice )
	{
		if ( !Choice )
		{
			return;
		}
		FWorldClassChoice::FCategory Sphere; // 詳細で選択された部品に属する欄だけを集める。
		for ( int32 Index = 0; Index < Choice->Properties.Num(); ++Index )
		{
			const auto& Field = Choice->Properties[Index]; // 派生クラスのプロパティも同じ型情報を使う。
			if ( Field.DeclaringStruct == "FSphereCollider" && MatchesField( Field, S.InspectorFilter ) )
			{
				Sphere.Fields.Add( Index );
			}
		}
		if ( !Sphere.Fields.IsEmpty() )
		{
			ImGui::PushID( *Choice->Name );
			SectionTitle( Choice->DisplayName.IsEmpty() ? *Choice->Name : *Choice->DisplayName );
			DrawCategory( S, Object, *Choice, &Sphere, true );
			ImGui::PopID();
		}
	};
	Draw( FindClassChoice( S.ActorClasses, Object.ActorClass ) );
	for ( const auto& Script : Object.Scripts )
	{
		Draw( FindClassChoice( S.ScriptClasses, Script ) );
	}
}
