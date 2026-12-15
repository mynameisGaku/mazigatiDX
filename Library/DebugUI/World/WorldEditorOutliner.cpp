#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Core/Collection/Map.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Asset/AssetBrowser.h"
#include "Library/DebugUI/Common/ImGuiTexture.h"
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/DebugUI/World/WorldEditorModelMaterialPanel.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/World/Editor/EditorOutliner.h"
#include "Library/Framework/World/Runtime/WorldCollision.h"
#include "Library/Framework/World/Definition/WorldHierarchy.h"

//=============================================================================
// ワールドエディタのアウトライナー（オブジェクトの一覧。選択・並べ替え・親子の付け替え）
//=============================================================================
namespace
{
	using FState = FWorldEditorState;
	using NWorldEditorUI::ObjectLabel;

	EWorldIssueSeverity WorstSeverity( const TArray<FWorldIssue>& Issues, int32 ObjectId, bool& bOutAny )
	{
		bOutAny = false;
		EWorldIssueSeverity Worst = EWorldIssueSeverity::Warning;
		for ( const FWorldIssue& Issue : Issues )
		{
			if ( Issue.ObjectId != ObjectId )
			{
				continue;
			}
			bOutAny = true;
			if ( Issue.Severity == EWorldIssueSeverity::Error )
			{
				Worst = EWorldIssueSeverity::Error;
			}
		}
		return Worst;
	}

	//=========================================================================
	// アウトライナー
	//=========================================================================
	CWorldEditorSession::ESelectMode GetSelectMode( const ImGuiIO& IO )
	{
		if ( IO.KeyCtrl )
		{
			return CWorldEditorSession::ESelectMode::Toggle;
		}
		return CWorldEditorSession::ESelectMode::Replace;
	}

	// 表示する代表的な部品を選ぶ。フィルターではこれ以外の部品名も検索可能。
	const char* ObjectKind( const FWorldObject& Object )
	{
		using NEditorCulture::Text;
		if ( Object.Prefab.IsSet() )
		{
			return Text( "プレハブ", "Prefab" );
		}
		if ( Object.Model.IsSet() )
		{
			return Text( "モデル", "Model" );
		}
		if ( Object.Mesh.IsSet() )
		{
			return Text( "メッシュ", "Mesh" );
		}
		if ( Object.Billboard.IsSet() )
		{
			return Text( "ビルボード", "Billboard" );
		}
		if ( Object.Sound.IsSet() )
		{
			return Text( "サウンド", "Sound" );
		}
		if ( Object.Effect.IsSet() )
		{
			return Text( "エフェクト", "Effect" );
		}
		if ( Object.Collider.IsSet() )
		{
			return Object.Collider.GetValue().bTrigger ? Text( "トリガー", "Trigger" ) : Text( "コライダー", "Collider" );
		}
		return Text( "アクター", "Actor" );
	}

	// オブジェクトの有効状態を示す目の印。ゲームでも無効な行は斜線を入れる。
	void DrawEye( ImDrawList& List, ImVec2 Center, bool bEnabled, ImU32 Color )
	{
		List.AddEllipse( Center, ImVec2( 5.5f, 3.5f ), Color, 0.0f, 16, 1.15f );
		List.AddCircleFilled( Center, 1.8f, Color, 10 );
		if ( !bEnabled )
		{
			List.AddLine( ImVec2( Center.x - 5, Center.y + 5 ), ImVec2( Center.x + 5, Center.y - 5 ), Color, 1.5f );
		}
	}

	// 既存の comp: 検索と同じ条件を、分類メニューからも選べるようにする。
	void DrawFilter( FState& S )
	{
		using NEditorCulture::Text;
		const float Height = ImGui::GetFrameHeight(); // 絞り込みと追加の操作欄。
		ImGui::InvisibleButton( "##FilterMenu", ImVec2( 25.0f, Height ) );
		auto& Draw = *ImGui::GetWindowDrawList(); // 検索欄と絞り込みの印。
		const ImVec2 First = ImGui::GetItemRectMin(); // 絞り込みボタンの原点。
		const float Y = First.y + Height * 0.5f; // 検索欄との共通の中心線。
		const ImU32 Color = ImGui::IsItemHovered() ? IM_COL32_WHITE : IM_COL32( 172, 172, 172, 255 ); // マウスが重なったボタンを強調する。
		for ( int32 Line = 0; Line < 3; ++Line )
		{
			Draw.AddLine( ImVec2( First.x + 2 + Line * 2, Y - 3 + Line * 3 ), ImVec2( First.x + 14 - Line * 2, Y - 3 + Line * 3 ), Color, 1.4f );
		}
		Draw.AddTriangleFilled( ImVec2( First.x + 17, Y - 1 ), ImVec2( First.x + 23, Y - 1 ), ImVec2( First.x + 20, Y + 2 ), Color );
		if ( ImGui::IsItemClicked() )
		{
			ImGui::OpenPopup( "##components" );
		}
		ImGui::SetItemTooltip( "%s", Text( "種類で絞り込む", "Filter by type" ) );
		if ( ImGui::BeginPopup( "##components" ) )
		{
			const auto Category = [&S]( const char* Label, const char* Query ) // メニューで選んだ条件を検索欄にも反映する。
			{
				if ( ImGui::MenuItem( Label, nullptr, S.OutlinerFilter == Query ) )
				{
					S.OutlinerFilter = Query;
				}
			};
			Category( Text( "すべて", "All" ), "" );
			ImGui::Separator();
			Category( Text( "モデル", "Model" ), "comp:Model" );
			Category( Text( "メッシュ", "Mesh" ), "comp:Mesh" );
			Category( Text( "プレハブ", "Prefab" ), "comp:Prefab" );
			Category( Text( "ビルボード", "Billboard" ), "comp:Billboard" );
			Category( Text( "エフェクト", "Effect" ), "comp:Effect" );
			Category( Text( "サウンド", "Sound" ), "comp:Sound" );
			Category( Text( "コライダー", "Collider" ), "comp:Collider" );
			ImGui::EndPopup();
		}
		ImGui::SameLine();
		const bool bClear = !S.OutlinerFilter.IsEmpty(); // 入力時だけ消去ボタンの幅を空ける。
		const float Buttons = ( Height + ImGui::GetStyle().ItemSpacing.x ) * ( bClear ? 2.0f : 1.0f ); // 欄の右側に残す幅。
		ImGui::PushStyleVar( ImGuiStyleVar_FramePadding, ImVec2( 19, 1 ) );
		ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding, 10.0f );
		ImGui::PushStyleColor( ImGuiCol_FrameBg, IM_COL32( 15, 15, 15, 255 ) );
		ImGui::SetNextItemWidth( NMath::Max( ImGui::GetContentRegionAvail().x - Buttons, 48.0f ) );
		NDebugUI::InputStringWithHint( "##Filter", Text( "検索...", "Search..." ), S.OutlinerFilter );
		const ImVec2 Lens( ImGui::GetItemRectMin().x + 8.5f, ImGui::GetItemRectMin().y + ImGui::GetItemRectSize().y * 0.5f - 1 ); // 虫眼鏡の中心。
		Draw.AddCircle( Lens, 4, IM_COL32( 159, 159, 159, 255 ), 16, 1.2f );
		Draw.AddLine( ImVec2( Lens.x + 3, Lens.y + 3 ), ImVec2( Lens.x + 6, Lens.y + 6 ), IM_COL32( 159, 159, 159, 255 ), 1.5f );
		ImGui::PopStyleColor();
		ImGui::PopStyleVar( 2 );
		ImGui::PushStyleColor( ImGuiCol_Button, IM_COL32( 0, 0, 0, 0 ) );
		if ( bClear )
		{
			ImGui::SameLine();
			if ( ImGui::Button( "x##ClearFilter", ImVec2( Height, Height ) ) )
			{
				S.OutlinerFilter.Empty();
			}
		}
		ImGui::SameLine();
		if ( ImGui::Button( "+##AddEmpty", ImVec2( Height, Height ) ) )
		{
			NWorldEditorUI::CreateEmptyAtView( S );
		}
		ImGui::SetItemTooltip( "%s", Text( "空のオブジェクトを追加", "Add empty object" ) );
		ImGui::PopStyleColor();
	}

	void DrawRowContextMenu( FState& S, const FWorldObject& Object )
	{
		CWorldEditorSession& Session = S.Session;
		if ( !ImGui::BeginPopupContextItem( "##RowMenu" ) )
		{
			return;
		}
		if ( !Session.IsSelected( Object.Id ) )
		{
			Session.Select( Object.Id );
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "子を追加", "Add child" ) ) )
		{
			Session.CreateEmpty( NWorld::ComputeWorldTransform( Session.Document.Get(), Object.Id ).Position, "Empty", Object.Id );
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( NEditorCulture::Text( "注視", "Focus" ), "F" ) )
		{
			Session.FocusSelection( NWorldEditorUI::MakeShapeContext( S ) );
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "複製", "Duplicate" ), "Ctrl+D" ) )
		{
			Session.DuplicateSelection();
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "コピー", "Copy" ), "Ctrl+C" ) )
		{
			Session.CopySelection();
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "子として貼り付け", "Paste as child" ), "", false, Session.CanPaste() ) )
		{
			Session.Paste( FVector3::Zero, Object.Id );
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( NEditorCulture::Text( "グループ化", "Group" ), "Ctrl+G" ) )
		{
			Session.GroupSelection();
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "グループ解除", "Ungroup" ), "Ctrl+Shift+G" ) )
		{
			Session.UngroupSelection();
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( NEditorCulture::Text( "削除", "Delete" ), "Del" ) )
		{
			Session.DeleteSelection();
		}
		ImGui::EndPopup();
	}

	// 行へのドロップ: オブジェクトの付け替え（手前 / 中 / 後ろ）と、アセットを子として置く
	void HandleRowDrop( FState& S, const FWorldObject& Object, const ImVec2& RowMin, const ImVec2& RowMax )
	{
		CWorldEditorSession& Session = S.Session;
		if ( !ImGui::BeginDragDropTarget() )
		{
			return;
		}
		ImDrawList* DL = ImGui::GetWindowDrawList();
		const float32 RowHeight = RowMax.y - RowMin.y;
		const float32 MouseY = ImGui::GetIO().MousePos.y;
		NWorldEdit::EWorldDropPosition Position = NWorldEdit::EWorldDropPosition::Inside;
		if ( MouseY < RowMin.y + RowHeight * 0.25f )
		{
			Position = NWorldEdit::EWorldDropPosition::Before;
		}
		else if ( MouseY > RowMax.y - RowHeight * 0.25f )
		{
			Position = NWorldEdit::EWorldDropPosition::After;
		}

		if ( const ImGuiPayload* Payload = ImGui::AcceptDragDropPayload( NWorldEditorUI::ObjectPayloadType, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect ) )
		{
			const bool bAllowed = NWorldEdit::CanMoveObjects( Session.Document.Get(), Session.GetSelection(), Object.Id, Position );
			const ImU32 Color = bAllowed ? IM_COL32( 255, 215, 60, 255 ) : IM_COL32( 230, 70, 60, 255 );
			if ( Position == NWorldEdit::EWorldDropPosition::Inside )
			{
				DL->AddRect( RowMin, RowMax, Color, 0.0f, 0, 2.0f );
			}
			else
			{
				const float32 Y = Position == NWorldEdit::EWorldDropPosition::Before ? RowMin.y : RowMax.y;
				DL->AddLine( ImVec2( RowMin.x, Y ), ImVec2( RowMax.x, Y ), Color, 2.0f );
			}
			if ( Payload->IsDelivery() && bAllowed )
			{
				Session.MoveSelection( Object.Id, Position );
			}
		}
		else if ( const ImGuiPayload* AssetPayload = ImGui::AcceptDragDropPayload( NWorldEditorUI::AssetPayloadType, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect ) )
		{
			DL->AddRect( RowMin, RowMax, IM_COL32( 255, 215, 60, 255 ), 0.0f, 0, 2.0f );
			if ( AssetPayload->IsDelivery() )
			{
				const FString Path( static_cast<const char*>( AssetPayload->Data ) );
				Session.CreateAsset( Path, NWorld::ComputeWorldTransform( Session.Document.Get(), Object.Id ).Position, S.AssetInfo.Get(), Object.Id );
			}
		}
		ImGui::EndDragDropTarget();
	}
}

void NWorldEditorUI::DrawOutliner( FWorldEditorState& S )
{
	if ( !BeginPanel( S, NEditorCulture::Text( "アウトライナー###World Outliner", "Outliner###World Outliner" ), &S.bShowOutliner, 0.60f, 0.04f, 0.39f, 0.33f ) )
	{
		return;
	}
	CWorldEditorSession& Session = S.Session;
	const FWorldDefinition& World = Session.Document.Get();
	const ImGuiIO& IO = ImGui::GetIO();

	using NEditorCulture::Text;
	DrawFilter( S );

	const TArray<FEditorOutlinerRow> Rows = NWorldEditor::BuildOutlinerRows( World, S.Collapsed, S.OutlinerFilter ); // 階層の開閉と検索を反映した順序。
	const float32 RowHeight = ImGui::GetTextLineHeight() + 2.0f; // 一行の上下に最小限の余白を残す。
	const float32 Indent = 12.0f; // 一段の字下げ幅。
	const float Width = ImGui::GetContentRegionAvail().x; // 見出しと行で共有する幅。
	const bool bShowType = Width >= 145.0f; // 狭くなったら名前を優先する。
	const ImVec2 Header = ImGui::GetCursorScreenPos(); // 列名はスクロール位置に関係なく固定する。
	const float TypeX = Header.x + Width * 0.68f; // 種類欄は右寄せ。
	const float Gutter = 19.0f; // 有効状態の切り替え。
	const ImU32 Muted = IM_COL32( 169, 169, 169, 255 ); // 見出しと未選択の補足情報。
	auto& Background = *ImGui::GetWindowDrawList(); // 固定見出しと集計行。
	Background.AddRectFilled( Header, ImVec2( Header.x + Width, Header.y + RowHeight + 2 ), IM_COL32( 46, 46, 46, 255 ) );
	DrawEye( Background, ImVec2( Header.x + Gutter * 0.5f, Header.y + RowHeight * 0.5f + 1 ), true, Muted );
	Background.AddLine( ImVec2( Header.x + Gutter, Header.y ), ImVec2( Header.x + Gutter, Header.y + RowHeight + 2 ), IM_COL32( 26, 26, 26, 255 ) );
	Background.AddText( ImVec2( Header.x + Gutter + Indent, Header.y + 2 ), Muted, Text( "名前", "Item Label" ) );
	if ( bShowType )
	{
		Background.AddLine( ImVec2( TypeX, Header.y ), ImVec2( TypeX, Header.y + RowHeight + 2 ), IM_COL32( 26, 26, 26, 255 ) );
		Background.AddText( ImVec2( TypeX + 5, Header.y + 2 ), Muted, Text( "タイプ", "Type" ) );
	}
	ImGui::Dummy( ImVec2( Width, RowHeight + 2 ) );
	const float FooterHeight = ImGui::GetFrameHeight() + 3; // 数を一覧の下に常に出す。
	ImGui::PushStyleColor( ImGuiCol_ChildBg, IM_COL32( 26, 26, 26, 255 ) );
	ImGui::BeginChild( "##Rows", ImVec2( 0.0f, NMath::Max( ImGui::GetContentRegionAvail().y - FooterHeight - ImGui::GetStyle().ItemSpacing.y, 1.0f ) ) );
	ImGui::PopStyleColor();
	if ( Rows.IsEmpty() && !S.OutlinerFilter.IsEmpty() )
	{
		ImGui::TextDisabled( "%s", Text( "該当なし", "No matches" ) );
	}
	ImDrawList* DL = ImGui::GetWindowDrawList();
	for ( int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex )
	{
		const FEditorOutlinerRow& Row = Rows[RowIndex];
		const FWorldObject* Object = World.FindObject( Row.ObjectId );
		if ( Object == nullptr )
		{
			continue;
		}
		ImGui::PushID( Row.ObjectId );

		const ImVec2 RowMin = ImGui::GetCursorScreenPos();
		const float32 RowWidth = ImGui::GetContentRegionAvail().x;
		const ImVec2 RowMax( RowMin.x + RowWidth, RowMin.y + RowHeight );
		const bool bSelected = Session.IsSelected( Row.ObjectId );
		if ( bSelected )
		{
			DL->AddRectFilled( RowMin, RowMax, Row.ObjectId == Session.GetPrimary() ? IM_COL32( 20, 89, 164, 230 ) : IM_COL32( 43, 77, 126, 190 ), 3.0f );
		}

		// 畳む / 開く
		const float32 ArrowX = RowMin.x + Gutter + NMath::Clamp( static_cast<float32>( Row.Depth ) * Indent, 0.0f, NMath::Max( 0.0f, ( bShowType ? TypeX : RowMax.x ) - RowMin.x - Gutter - 57.0f ) ); // 深い階層でも名前の選択領域を残す。
		if ( Row.bHasChildren )
		{
			ImGui::SetCursorScreenPos( ImVec2( ArrowX, RowMin.y ) );
			if ( ImGui::InvisibleButton( "##Arrow", ImVec2( Indent, RowHeight ) ) )
			{
				if ( S.Collapsed.Contains( Row.ObjectId ) )
				{
					S.Collapsed.Remove( Row.ObjectId );
				}
				else
				{
					S.Collapsed.Add( Row.ObjectId );
				}
			}
			const float32 CenterY = RowMin.y + RowHeight * 0.5f;
			if ( Row.bExpanded )
			{
				DL->AddTriangleFilled( ImVec2( ArrowX + 3.0f, CenterY - 3.0f ), ImVec2( ArrowX + 11.0f, CenterY - 3.0f ), ImVec2( ArrowX + 7.0f, CenterY + 4.0f ), IM_COL32( 210, 210, 220, 255 ) );
			}
			else
			{
				DL->AddTriangleFilled( ImVec2( ArrowX + 4.0f, CenterY - 5.0f ), ImVec2( ArrowX + 4.0f, CenterY + 5.0f ), ImVec2( ArrowX + 11.0f, CenterY ), IM_COL32( 210, 210, 220, 255 ) );
			}
		}

		// 目の操作はビューポートだけに反映し、ゲームでの有効状態は「詳細」に任せる。
		ImGui::SetCursorScreenPos( RowMin );
		if ( ImGui::InvisibleButton( "##Visible", ImVec2( Gutter, RowHeight ) ) )
		{
			if ( S.HiddenInEditor.Contains( Row.ObjectId ) )
			{
				S.HiddenInEditor.Remove( Row.ObjectId );
			}
			else
			{
				S.HiddenInEditor.Add( Row.ObjectId );
			}
		}
		const bool bVisible = !S.HiddenInEditor.Contains( Row.ObjectId ); // 操作後の表示状態。
		const bool bEyeHovered = ImGui::IsItemHovered(); // 表示中の行はカーソルを合わせたときだけ印を出す。
		if ( bEyeHovered || !bVisible || bSelected || ImGui::IsMouseHoveringRect( RowMin, RowMax ) )
		{
			DrawEye( *DL, ImVec2( RowMin.x + Gutter * 0.5f, RowMin.y + RowHeight * 0.5f ), bVisible, bEyeHovered ? IM_COL32_WHITE : Muted );
		}
		ImGui::SetItemTooltip( "%s", bVisible ? Text( "ビューポートで非表示", "Hide in viewport" ) : Text( "ビューポートに表示", "Show in viewport" ) );

		const float32 NameX = ArrowX + Indent; // 三角印以降の行全体で選択・ドラッグできる。
		ImGui::SetCursorScreenPos( ImVec2( NameX, RowMin.y ) );
		bool bAny = false;
		const EWorldIssueSeverity Severity = WorstSeverity( S.Issues, Row.ObjectId, bAny );
		const bool bDim = !bVisible || !Object->bEnabled || !Row.bMatch;
		const bool bClicked = ImGui::Selectable( "##object", false, ImGuiSelectableFlags_AllowDoubleClick, ImVec2( NMath::Max( RowMax.x - NameX, 1.0f ), RowHeight ) );
		const bool bItemHovered = ImGui::IsItemHovered();
		const float TextX = NameX + 14; // 種別の小さな印と名前を分ける。
		const float EndX = ( bShowType ? TypeX : RowMax.x ) - ( bAny ? 13.0f : 3.0f ); // 検証印は名前と重ねない。
		const ImVec2 Marker( NameX + 5, RowMin.y + RowHeight * 0.5f ); // 階層を示すフォルダーか、立体の印。
		if ( Row.bHasChildren )
		{
			DL->AddRectFilled( ImVec2( Marker.x - 5, Marker.y - 4 ), ImVec2( Marker.x, Marker.y - 1 ), IM_COL32( 171, 135, 68, 255 ), 1 );
			DL->AddRectFilled( ImVec2( Marker.x - 5, Marker.y - 2 ), ImVec2( Marker.x + 5, Marker.y + 4 ), IM_COL32( 204, 167, 97, 255 ), 1 );
		}
		else
		{
			DL->AddQuadFilled( ImVec2( Marker.x - 5, Marker.y - 2 ), ImVec2( Marker.x, Marker.y - 5 ), ImVec2( Marker.x + 5, Marker.y - 2 ), Marker, Muted );
			DL->AddTriangleFilled( ImVec2( Marker.x - 5, Marker.y - 1 ), ImVec2( Marker.x + 5, Marker.y - 1 ), ImVec2( Marker.x, Marker.y + 5 ), IM_COL32( 127, 127, 127, 255 ) );
		}
		if ( TextX < EndX )
		{
			DL->PushClipRect( ImVec2( TextX, RowMin.y ), ImVec2( EndX, RowMax.y ), true );
			DL->AddText( ImVec2( TextX, RowMin.y + 1 ), bDim ? IM_COL32( 118, 118, 118, 255 ) : IM_COL32( 215, 215, 215, 255 ), Object->Name.IsEmpty() ? Text( "無名", "Unnamed" ) : UI_TEXT( Object->Name ) );
			DL->PopClipRect();
		}
		if ( bShowType )
		{
			DL->AddText( ImVec2( TypeX + 5, RowMin.y + 1 ), Muted, ObjectKind( *Object ) );
		}
		if ( bItemHovered )
		{
			ImGui::SetItemTooltip( "%s   %s", UI_TEXT( ObjectLabel( *Object ) ), ObjectKind( *Object ) );
		}
		if ( bClicked )
		{
			// 同じアクターを選び直したときも、固定していない詳細は親行へ戻す。
			if ( S.PinnedObject == WorldNoId )
			{
				S.InspectorComponents.Reset();
			}
			if ( IO.KeyShift && S.LastClickedId != WorldNoId )
			{
				// 見えている行の、最後にクリックしたものから、ここまで
				int32 From = INDEX_NONE;
				for ( int32 i = 0; i < Rows.Num(); ++i )
				{
					if ( Rows[i].ObjectId == S.LastClickedId )
					{
						From = i;
					}
				}
				if ( From != INDEX_NONE )
				{
					TArray<int32> Range;
					for ( int32 i = NMath::Min( From, RowIndex ); i <= NMath::Max( From, RowIndex ); ++i )
					{
						Range.Add( Rows[i].ObjectId );
					}
					Session.SetSelection( Range );
				}
			}
			else
			{
				Session.Select( Row.ObjectId, GetSelectMode( IO ) );
				S.LastClickedId = Row.ObjectId;
			}
			if ( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
			{
				Session.FocusSelection( NWorldEditorUI::MakeShapeContext( S ) );
			}
		}

		if ( bAny )
		{
			DL->AddCircleFilled( ImVec2( EndX + 6.0f, RowMin.y + RowHeight * 0.5f ), 3.5f, Severity == EWorldIssueSeverity::Error ? IM_COL32( 235, 80, 70, 255 ) : IM_COL32( 235, 190, 60, 255 ) );
		}

		// ドラッグ（選択を動かす）
		if ( ImGui::BeginDragDropSource( ImGuiDragDropFlags_None ) )
		{
			if ( !Session.IsSelected( Row.ObjectId ) )
			{
				Session.Select( Row.ObjectId );
			}
			int32 Dummy = Row.ObjectId;
			ImGui::SetDragDropPayload( NWorldEditorUI::ObjectPayloadType, &Dummy, sizeof( Dummy ) );
			ImGui::Text( NEditorCulture::Text( "%d 個", "%d objects" ), Session.GetSelection().Num() );
			ImGui::EndDragDropSource();
		}
		HandleRowDrop( S, *Object, RowMin, RowMax );
		DrawRowContextMenu( S, *Object );

		ImGui::SetCursorScreenPos( ImVec2( RowMin.x, RowMax.y - ImGui::GetStyle().ItemSpacing.y ) );
		ImGui::Dummy( ImVec2( RowWidth, 0.0f ) );
		ImGui::PopID();
	}

	// 空きの場所: クリックで選択を外す。ここへオブジェクトをドロップすると最上位になる
	const ImVec2 Rest = ImGui::GetContentRegionAvail();
	if ( Rest.y > 4.0f )
	{
		ImGui::InvisibleButton( "##Rest", ImVec2( NMath::Max( Rest.x, 1.0f ), NMath::Max( Rest.y, 1.0f ) ) );
		if ( ImGui::IsItemClicked( ImGuiMouseButton_Left ) )
		{
			Session.ClearSelection();
		}
		if ( ImGui::BeginDragDropTarget() )
		{
			if ( const ImGuiPayload* Payload = ImGui::AcceptDragDropPayload( NWorldEditorUI::ObjectPayloadType ) )
			{
				(void)Payload;
				TWorldDocument::FBatch Batch( Session.Document );
				for ( const int32 Root : Session.GetSelectedRoots() )
				{
					NWorldEdit::Reparent( Session.Document, Root, WorldNoId, WorldNoId, true );
				}
			}
			ImGui::EndDragDropTarget();
		}
	}
	ImGui::EndChild();
	const ImVec2 Footer = ImGui::GetCursorScreenPos(); // スクロールから独立した全体の数と選択数。
	Background.AddRectFilled( Footer, ImVec2( Footer.x + Width, Footer.y + FooterHeight ), IM_COL32( 47, 47, 47, 255 ) );
	ImGui::SetCursorPosX( ImGui::GetCursorPosX() + 6 );
	ImGui::AlignTextToFramePadding();
	ImGui::TextDisabled( Text( "%d アクター   選択 %d", "%d actors   %d selected" ), World.Objects.Num(), Session.GetSelection().Num() );
	ImGui::End();
}
