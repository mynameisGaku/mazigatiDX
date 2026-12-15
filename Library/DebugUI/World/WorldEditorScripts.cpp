// SPDX-License-Identifier: MIT
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/DebugUI/Common/EditorCulture.h"

const FWorldClassChoice* NWorldEditorUI::FindClassChoice( const TArray<FWorldClassChoice>& Choices, const FString& Name )
{
	for ( const auto& Choice : Choices )
	{
		if ( Choice.Name == Name )
		{
			return &Choice;
		}
	}
	return nullptr;
}

namespace
{
	using NEditorCulture::Text;
	using NWorldEditorUI::FindClassChoice;

	// 選択中のアクターに共通して実行できる編集。
	enum class EClassEdit
	{
		SetParent, // 生成クラスを変更する。
		Add, // 同名の部品がない場合だけ加える。
		Remove, // 同名の部品だけ取り外す。
	};

	// 一度の選択変更を一つの履歴にする。固定した詳細パネルは他の選択に追従しない。
	bool ApplyClass( FWorldEditorState& S, int32 Id, const FString& Name, EClassEdit Edit )
	{
		auto& Document = S.Session.Document; // 複数選択でも同じ文書を更新する。
		const auto& Selected = S.Session.GetSelection(); // 固定していないときにまとめて扱う候補。
		TWorldDocument::FBatch Batch( Document ); // 変更がない項目は編集を開始しない。
		const auto Apply = [&]( int32 Target )
		{
			const auto* Object = Document.Get().FindObject( Target ); // 削除直後の選択を無視する。
			if ( !Object )
			{
				return false;
			}
			const int32 Index = Object->Scripts.Find( Name ); // 一覧の順序はアクターごとに違ってよい。
			if ( ( Edit == EClassEdit::SetParent && Object->ActorClass == Name ) || ( Edit == EClassEdit::Add && Index != INDEX_NONE ) || ( Edit == EClassEdit::Remove && Index == INDEX_NONE ) )
			{
				return false;
			}
			auto& Edited = *NWorldEdit::EditObject( Document, Target ); // モデルや親子関係は保持する。
			if ( Edit == EClassEdit::Remove )
			{
				Edited.ClearClassProps( Name );
				Edited.Scripts.RemoveAt( Index );
			}
			else if ( Edit == EClassEdit::Add )
			{
				Edited.Scripts.Add( Name );
			}
			else
			{
				Edited.ClearClassProps( Edited.ActorClass );
				Edited.ActorClass = Name;
			}
			return true;
		};
		if ( S.PinnedObject != WorldNoId || !Selected.Contains( Id ) )
		{
			return Apply( Id );
		}
		bool bChanged = false; // 一つでも変更した場合だけ選択を更新する。
		for ( int32 Target : Selected )
		{
			bChanged |= Apply( Target );
		}
		return bChanged;
	}

	// 継承元も検索できるようにし、登録がないプロジェクトでは必要な操作だけを短く表示する。
	void DrawFilter( FWorldEditorState& S, const TArray<FWorldClassChoice>& Classes )
	{
		if ( ImGui::IsWindowAppearing() )
		{
			S.ClassFilter.Empty();
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::SetNextItemWidth( ImGui::GetFontSize() * 16.0f );
		NDebugUI::InputStringWithHint( "##ClassFilter", Text( "クラスを検索", "Search classes" ), S.ClassFilter );
		if ( Classes.IsEmpty() )
		{
			ImGui::TextDisabled( "%s", Text( "登録後にゲームをビルド", "Build game after registration" ) );
		}
	}

	// 表示名を変えた後も、継承元や実際のクラス名を確認できるようにする。
	void ClassTooltip( const FWorldClassChoice& Choice )
	{
		ImGui::SetItemTooltip( "%s  (%s %s)%s%s", *Choice.Name, Text( "継承元", "Base class" ), *Choice.Parent, Choice.ToolTip.IsEmpty() ? "" : "\n", *Choice.ToolTip );
	}

	// クラスと登録した基底クラスを別々に表示する。
	bool ClassRow( const FWorldEditorState& S, const FWorldClassChoice& Choice, bool bSelected, bool bDisabled )
	{
		if ( !S.ClassFilter.IsEmpty() && !Choice.Name.Contains( S.ClassFilter, ESearchCase::IgnoreCase ) && !Choice.DisplayName.Contains( S.ClassFilter, ESearchCase::IgnoreCase ) && !Choice.Parent.Contains( S.ClassFilter, ESearchCase::IgnoreCase ) )
		{
			return false;
		}
		ImGui::PushID( *Choice.Name );
		ImGui::BeginDisabled( bDisabled );
		const bool bChosen = ImGui::Selectable( Choice.DisplayName.IsEmpty() ? *Choice.Name : *Choice.DisplayName, bSelected ); // 同名の表示でも保存する型を区別する。
		ClassTooltip( Choice );
		ImGui::EndDisabled();
		ImGui::PopID();
		return bChosen;
	}

	// 一つの部品を別のクラスに入れ替える。追加順や他のスクリプトは保持する。
	bool DrawScriptRow( FWorldEditorState& S, const FWorldObject& Object, int32 Index )
	{
		const FString Name = Object.Scripts[Index]; // 編集で元の配列が変わる前に確保する。
		const int32 Id = Object.Id; // 編集対象のアクター。
		const auto* Script = FindClassChoice( S.ScriptClasses, Name ); // 未登録の名前も保存したまま直せる。
		const FString Title = Script ? ( Script->DisplayName.IsEmpty() ? Name : Script->DisplayName ) : Name + Text( "（未登録）", " (missing)" ); // 不一致は該当する行だけに示す。
		const float32 Button = ImGui::GetFrameHeight(); // 順序と削除の各ボタンを正方形にする。
		ImGui::SetNextItemWidth( NMath::Max( 40.0f, ImGui::GetContentRegionAvail().x - 3.0f * ( Button + ImGui::GetStyle().ItemSpacing.x ) ) );
		if ( ImGui::BeginCombo( "##Script", *Title ) )
		{
			DrawFilter( S, S.ScriptClasses );
			bool bChanged = false; // 選択を確定したら元の配列の参照を使わない。
			for ( const auto& Choice : S.ScriptClasses )
			{
				if ( ClassRow( S, Choice, Choice.Name == Name, Object.Scripts.Contains( Choice.Name ) ) )
				{
					auto& Edited = *NWorldEdit::EditObject( S.Session.Document, Id ); // 取り消したときは元の設定も復元する。
					Edited.ClearClassProps( Name );
					Edited.Scripts[Index] = Choice.Name;
					if ( !S.InspectorComponents.IsEmpty() )
					{
						S.InspectorComponents = { "Script." + Choice.Name };
					}
					bChanged = true;
					break;
				}
			}
			ImGui::EndCombo();
			if ( bChanged )
			{
				return true;
			}
		}
		else if ( Script )
		{
			ClassTooltip( *Script );
		}
		for ( int32 Step : { -1, 1 } )
		{
			ImGui::SameLine();
			ImGui::BeginDisabled( Index + Step < 0 || Index + Step >= Object.Scripts.Num() );
			const bool bMove = ImGui::ArrowButton( Step < 0 ? "##Up" : "##Down", Step < 0 ? ImGuiDir_Up : ImGuiDir_Down ); // 設置時の追加順を変更する。
			ImGui::EndDisabled();
			if ( bMove )
			{
				NWorldEdit::EditObject( S.Session.Document, Id )->Scripts.Swap( Index, Index + Step );
				return true;
			}
		}
		ImGui::SameLine();
		if ( ImGui::Button( "x", ImVec2( Button, Button ) ) )
		{
			NWorldEditorUI::RemoveScript( S, Id, Name );
			S.InspectorComponents.Reset();
			return true;
		}
		ImGui::SetItemTooltip( "%s", Text( "スクリプトを削除", "Remove script" ) );
		return false;
	}
}

bool NWorldEditorUI::SetActorClass( FWorldEditorState& S, int32 Id, const FString& Name )
{
	return ( Name.IsEmpty() || FindClassChoice( S.ActorClasses, Name ) ) && ApplyClass( S, Id, Name, EClassEdit::SetParent );
}

bool NWorldEditorUI::AddScript( FWorldEditorState& S, int32 Id, const FString& Name )
{
	return !Name.IsEmpty() && FindClassChoice( S.ScriptClasses, Name ) && ApplyClass( S, Id, Name, EClassEdit::Add );
}

bool NWorldEditorUI::RemoveScript( FWorldEditorState& S, int32 Id, const FString& Name )
{
	return ApplyClass( S, Id, Name, EClassEdit::Remove );
}

void NWorldEditorUI::DrawScriptMenu( FWorldEditorState& S, const FWorldObject& Object )
{
	ImGui::Separator();
	if ( ImGui::BeginMenu( Text( "C++ スクリプト", "C++ Script" ) ) )
	{
		DrawFilter( S, S.ScriptClasses );
		const bool bMulti = S.PinnedObject == WorldNoId && S.Session.GetSelection().Num() > 1; // 複数選択時は未追加の相手だけに付ける。
		for ( const auto& Choice : S.ScriptClasses )
		{
			const bool bAttached = Object.Scripts.Contains( Choice.Name ); // 表示中のアクターに付いている印。
			if ( ClassRow( S, Choice, bAttached, !bMulti && bAttached ) )
			{
				AddScript( S, Object.Id, Choice.Name );
				S.InspectorComponents = { "Script." + Choice.Name };
				S.InspectorFilter.Empty();
				break;
			}
		}
		ImGui::EndMenu();
	}
}

void NWorldEditorUI::DrawClassSettings( FWorldEditorState& S, const FWorldObject& Object )
{
	const auto Matches = [&]( const FString& Label ) { return S.InspectorFilter.IsEmpty() || Label.Contains( S.InspectorFilter, ESearchCase::IgnoreCase ); }; // 名前と日英の項目名で探す。
	const auto* Actor = FindClassChoice( S.ActorClasses, Object.ActorClass ); // 標準の配置物には追加の項目がない。
	const bool bShowActor = Matches( "親クラス 継承元 C++ parent class actor class" ) || Matches( Object.ActorClass ) || ( Actor && Matches( Actor->DisplayName ) ); // 型名に一致した場合は全項目を表示する。
	if ( S.InspectorComponents.IsEmpty() && ( bShowActor || MatchesClassProperty( Actor, S.InspectorFilter ) ) )
	{
		const bool bDefault = Object.ActorClass.IsEmpty(); // 未指定なら従来どおりの置き物。
		const FString& Label = Actor && !Actor->DisplayName.IsEmpty() ? Actor->DisplayName : Object.ActorClass; // 表示名の有無にかかわらず、選択判定には型名を使う。
		const FString Title = bDefault ? FString( "CGameObject" ) : ( Actor ? Label : Object.ActorClass + Text( "（未登録）", " (missing)" ) ); // 現在の生成クラス。
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted( Text( "親クラス", "Parent Class" ) );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( -FLT_MIN );
		if ( ImGui::BeginCombo( "##ActorClass", *Title ) )
		{
			DrawFilter( S, S.ActorClasses );
			if ( ImGui::Selectable( "CGameObject", bDefault ) )
			{
				SetActorClass( S, Object.Id, FString() );
			}
			else
			{
				for ( const auto& Choice : S.ActorClasses )
				{
					if ( ClassRow( S, Choice, Choice.Name == Object.ActorClass, false ) )
					{
						SetActorClass( S, Object.Id, Choice.Name );
						break;
					}
				}
			}
			ImGui::EndCombo();
			return;
		}
		if ( Actor )
		{
			ClassTooltip( *Actor );
		}
		DrawClassProperties( S, Object, Actor, bShowActor );
	}
	bool bHeading = false; // 絞り込みで何も残らない場合は見出しも消す。
	for ( int32 Index = 0; Index < Object.Scripts.Num(); ++Index )
	{
		const FString& Name = Object.Scripts[Index]; // 一覧の選択は入れ替えても型名で維持する。
		const auto* Script = FindClassChoice( S.ScriptClasses, Name ); // 未登録でも行の削除と差し替えはできる。
		const bool bShowScript = Matches( "C++ スクリプト script" ) || Matches( Name ) || ( Script && Matches( Script->DisplayName ) ); // 項目で検索したときはその項目だけに絞る。
		if ( ( !S.InspectorComponents.IsEmpty() && !S.InspectorComponents.Contains( "Script." + Name ) ) || ( !bShowScript && !MatchesClassProperty( Script, S.InspectorFilter ) ) )
		{
			continue;
		}
		if ( !bHeading )
		{
			SectionTitle( Text( "C++ スクリプト", "C++ Scripts" ) );
			bHeading = true;
		}
		ImGui::PushID( Index );
		const bool bChanged = DrawScriptRow( S, Object, Index ); // 配列の長さが変わり得る。
		if ( !bChanged )
		{
			DrawClassProperties( S, Object, Script, bShowScript );
		}
		ImGui::PopID();
		if ( bChanged )
		{
			break;
		}
	}
}
