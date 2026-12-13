// SPDX-License-Identifier: MIT
#include "WorldEditorInternal.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Framework/Asset/AssetSubsystem.h"

const char* NWorldEditorUI::GetShapeLabel( EEditMeshPrimitive Kind )
{
	switch ( Kind )
	{
	case EEditMeshPrimitive::Box: return NEditorCulture::Text( "立方体", "Cube" );
	case EEditMeshPrimitive::Cone: return NEditorCulture::Text( "円錐", "Cone" );
	case EEditMeshPrimitive::Plane: return NEditorCulture::Text( "平面", "Plane" );
	case EEditMeshPrimitive::Cylinder: return NEditorCulture::Text( "円柱", "Cylinder" );
	case EEditMeshPrimitive::Sphere: return NEditorCulture::Text( "球", "Sphere" );
	case EEditMeshPrimitive::Ramp: return NEditorCulture::Text( "斜面", "Ramp" );
	case EEditMeshPrimitive::Stairs: return NEditorCulture::Text( "階段", "Stairs" );
	default: return "";
	}
}

namespace
{
	using FState = FWorldEditorState;

	// 作成するメッシュの形を、画像の読み込みを伴わない小さな立体図で表示する。
	void DrawPrimitiveIcon( ImDrawList& List, ImVec2 Center, EEditMeshPrimitive Shape )
	{
		const auto P = [Center]( float x, float y ) { return ImVec2( Center.x + 0.60f * x, Center.y + 0.60f * y ); }; // 図の中心からの相対位置。
		const ImU32 Top = IM_COL32( 221, 221, 221, 255 ); // 天面。
		const ImU32 Left = IM_COL32( 148, 148, 148, 255 ); // 正面。
		const ImU32 Right = IM_COL32( 80, 80, 80, 255 ); // 側面。
		List.AddEllipseFilled( P( 1, 15 ), ImVec2( 11, 3 ), IM_COL32( 0, 0, 0, 145 ) );
		if ( Shape == EEditMeshPrimitive::Sphere )
		{
			for ( int32 Layer = 0; Layer < 14; ++Layer )
			{
				const float T = static_cast<float>( Layer ) / 14.0f; // 光源を左上に寄せた同心円の位置。
				const int32 Grey = 52 + static_cast<int32>( 204 * T ); // 輪郭から中心に向かう明度。
				List.AddCircleFilled( P( -5 * T, -6 * T ), 10 * ( 1 - T ), IM_COL32( Grey, Grey, Grey, 255 ), 24 );
			}
		}
		else if ( Shape == EEditMeshPrimitive::Cylinder || Shape == EEditMeshPrimitive::Cone )
		{
			const bool bCone = Shape == EEditMeshPrimitive::Cone; // 円錐は上端を一点へ絞る。
			List.AddEllipseFilled( P( 0, 10 ), ImVec2( 8.5f, 3.5f ), Right, 0, 28 );
			for ( int32 Band = 0; Band < 16; ++Band )
			{
				const float A = -14.0f + Band * 1.75f; // 側面の左端。
				const float B = A + 2.2f; // 描画時の隙間を防ぐため少し重ねる。
				const float Light = NMath::Max( 0.0f, 1.0f - NMath::Abs( A + 4.0f ) / 15.0f ); // 曲面の反射。
				const int32 Tone = 61 + static_cast<int32>( 171 * Light * Light ); // 金属調の明度。
				const ImU32 Color = IM_COL32( Tone, Tone, Tone, 255 ); // 各帯に共通の色。
				const float Y = 15.0f - 0.024f * A * A; // 底面の手前の弧。
				if ( bCone )
				{
					List.AddTriangleFilled( P( A - 0.8f, Y ), P( 0, -17 ), P( B + 0.8f, Y ), Color );
				}
				else
				{
					List.AddRectFilled( P( A, -10 ), P( B, Y ), Color );
				}
			}
			if ( !bCone )
			{
				List.AddEllipseFilled( P( 0, -10 ), ImVec2( 8.5f, 3.5f ), Top, 0, 28 );
			}
		}
		else if ( Shape == EEditMeshPrimitive::Ramp )
		{
			List.AddTriangleFilled( P( -17, 4 ), P( 6, 15 ), P( 6, -7 ), Left );
			List.AddQuadFilled( P( 6, -7 ), P( 17, -13 ), P( 17, 8 ), P( 6, 15 ), Right );
			List.AddQuadFilled( P( -17, 4 ), P( -6, -2 ), P( 17, -13 ), P( 6, -7 ), Top );
		}
		else if ( Shape == EEditMeshPrimitive::Stairs )
		{
			for ( int32 Step = 2; Step >= 0; --Step )
			{
				const float X = -16.0f + Step * 7.0f; // 奥へ向かって段を上げる。
				const float Y = 3.0f - Step * 7.0f; // 各段の高さ。
				List.AddQuadFilled( P( X, Y ), P( X + 12, Y + 6 ), P( X + 12, 16 ), P( X, 10 ), Left );
				List.AddQuadFilled( P( X + 12, Y + 6 ), P( X + 19, Y + 2 ), P( X + 19, 12 ), P( X + 12, 16 ), Right );
				List.AddQuadFilled( P( X, Y ), P( X + 7, Y - 4 ), P( X + 19, Y + 2 ), P( X + 12, Y + 6 ), Top );
			}
		}
		else
		{
			const float H = Shape == EEditMeshPrimitive::Plane ? 1.0f : 9.0f; // 平面だけ厚みを抑える。
			List.AddQuadFilled( P( -16, -H ), P( 0, 8 - H ), P( 0, H + 8 ), P( -16, H ), Left );
			List.AddQuadFilled( P( 0, 8 - H ), P( 16, -H ), P( 16, H ), P( 0, H + 8 ), Right );
			List.AddQuadFilled( P( -16, -H ), P( 0, -8 - H ), P( 16, -H ), P( 0, 8 - H ), Top );
		}
	}

	// 編集可能な種類だけを登録する。保存用のキーと選択中の言語での名前は分ける。
	enum class EGroup : int32 { Favorites, Recent, Basic, Shapes, Volumes, All };

	struct FPlaceable
	{
		const char* Key; // ドラッグと保存に使う英語名。
		const char* Japanese; // 検索に使うもう一方の名前。
		EGroup Group; // 検索前の分類。
		EEditMeshPrimitive Shape; // メッシュの種類または一覧のアイコン。
	};

	// シェイプの並びは配置メニューに合わせ、独自の形状は「すべて」で扱う。
	constexpr FPlaceable Actors[] =
	{
		{ "Actor", "アクター", EGroup::Basic, EEditMeshPrimitive::Box },
		{ "Camera", "カメラ", EGroup::Basic, EEditMeshPrimitive::Box },
		{ "Trigger Box", "箱トリガー", EGroup::Basic, EEditMeshPrimitive::Box },
		{ "Trigger Sphere", "球トリガー", EGroup::Basic, EEditMeshPrimitive::Sphere },
		{ "Cube", "立方体", EGroup::Shapes, EEditMeshPrimitive::Box },
		{ "Sphere", "球", EGroup::Shapes, EEditMeshPrimitive::Sphere },
		{ "Cylinder", "円柱", EGroup::Shapes, EEditMeshPrimitive::Cylinder },
		{ "Cone", "円錐", EGroup::Shapes, EEditMeshPrimitive::Cone },
		{ "Plane", "平面", EGroup::Shapes, EEditMeshPrimitive::Plane },
		{ "Post Process Volume", "ポストプロセスボリューム", EGroup::Volumes, EEditMeshPrimitive::Box },
		{ "Ramp", "斜面", EGroup::All, EEditMeshPrimitive::Ramp },
		{ "Stairs", "階段", EGroup::All, EEditMeshPrimitive::Stairs },
	};

	// 古い履歴の未登録の名前は無視する。
	const FPlaceable* FindActor( const FString& Key )
	{
		for ( const auto& Actor : Actors )
		{
			if ( Key == Actor.Key )
			{
				return &Actor;
			}
		}
		return nullptr;
	}

	// カテゴリーのアイコンは拡大率に依存する記号フォントを使わず線で描く。
	void CategoryIcon( EGroup Group, ImDrawList& Draw, ImVec2 Center )
	{
		const auto P = [Center]( float X, float Y ) { return ImVec2( Center.x + X * 0.71f, Center.y + Y * 0.71f ); }; // アイコン内の座標。
		const ImU32 Color = ImGui::GetColorU32( ImGuiCol_Text ); // 通常の文字色。
		switch ( Group )
		{
		case EGroup::Favorites:
			for ( int32 Side = 0; Side < 5; ++Side )
			{
				const float Angle = 1.256637f * Side - 1.570796f; // 星の五つの頂点。
				Draw.AddTriangleFilled( P( NMath::Cos( Angle ) * 10, NMath::Sin( Angle ) * 10 ), P( NMath::Cos( Angle + 2.513274f ) * 6, NMath::Sin( Angle + 2.513274f ) * 6 ), P( NMath::Cos( Angle - 2.513274f ) * 6, NMath::Sin( Angle - 2.513274f ) * 6 ), Color );
			}
			break;
		case EGroup::Recent:
			Draw.AddCircle( Center, 6, Color, 20, 1.2f );
			Draw.AddLine( P( 0, -5 ), Center, Color, 1.5f );
			Draw.AddLine( Center, P( 4, 2 ), Color, 1.5f );
			break;
		case EGroup::Basic:
			Draw.AddQuad( P( 0, -9 ), P( 9, -5 ), P( 0, 0 ), P( -9, -5 ), Color, 1.5f );
			Draw.AddQuad( P( -9, -5 ), P( 0, 0 ), P( 0, 9 ), P( -9, 4 ), Color, 1.5f );
			Draw.AddQuad( P( 9, -5 ), P( 0, 0 ), P( 0, 9 ), P( 9, 4 ), Color, 1.5f );
			break;
		case EGroup::Shapes:
			Draw.AddTriangleFilled( P( -5, -1 ), P( 0, -10 ), P( 5, -1 ), Color );
			Draw.AddRectFilled( P( -9, 1 ), P( -1, 9 ), Color );
			Draw.AddCircleFilled( P( 5, 5 ), 3, Color );
			break;
		case EGroup::Volumes:
			Draw.AddRect( P( -9, -5 ), P( 5, 9 ), Color, 0.0f, 1.2f );
			Draw.AddRect( P( -5, -9 ), P( 9, 5 ), Color, 0.0f, 1.2f );
			Draw.AddLine( P( -9, -5 ), P( -5, -9 ), Color );
			Draw.AddLine( P( 5, 9 ), P( 9, 5 ), Color );
			break;
		case EGroup::All:
			for ( float Y = -6.0f; Y <= 6.0f; Y += 6.0f )
			{
				Draw.AddRectFilled( P( -9, Y - 1 ), P( -6, Y + 2 ), Color );
				Draw.AddRectFilled( P( -3, Y - 1 ), P( 9, Y + 2 ), Color );
			}
			break;
		}
	}

	// 検索中はカテゴリーを限定しない。カテゴリーに戻すと検索を解除する。
	EGroup DrawCategories( FState& S )
	{
		using NEditorCulture::Text;
		const char* Names[] = { Text( "お気に入り", "Favorites" ), Text( "最近", "Recent" ), Text( "基本", "Basic" ), Text( "シェイプ", "Shapes" ), Text( "ボリューム", "Volumes" ), Text( "すべて", "All" ) }; // 横一列の分類。
		const bool bLabels = S.PlacementHistory.ShowLabels(); // 選択中の分類名だけを中央に出す。
		const float Available = ImGui::GetContentRegionAvail().x; // ドッキングの幅に追従する。
		const float Gap = 3.0f; // アイコン間の隙間。
		const float Width = NMath::Clamp( ( Available + Gap ) / static_cast<float>( IM_ARRAYSIZE( Names ) ) - Gap, 15.0f, 23.0f ); // 各アイコンの幅。
		const float Height = 22.0f; // 検索欄と同じ程度の高さ。
		ImGui::Spacing();
		ImGui::SetCursorPosX( ImGui::GetCursorPosX() + NMath::Max( ( Available - ( Width + Gap ) * static_cast<float>( IM_ARRAYSIZE( Names ) ) + Gap ) * 0.5f, 0.0f ) );
		const ImGuiID Id = ImGui::GetID( "##group" ); // 各配置パネルで最後に選択した分類。
		int32 Current = ImGui::GetStateStorage()->GetInt( Id, static_cast<int32>( EGroup::Basic ) );
		for ( int32 Index = 0; Index < IM_ARRAYSIZE( Names ); ++Index )
		{
			const bool bActive = Current == Index && S.PlacementSearch.IsEmpty(); // 検索中は選択色を外す。
			if ( Index )
			{
				ImGui::SameLine( 0, Gap );
			}
			ImGui::PushID( Index );
			ImGui::PushStyleColor( ImGuiCol_Button, bActive ? IM_COL32( 12, 103, 206, 255 ) : IM_COL32( 49, 49, 49, 255 ) );
			if ( ImGui::Button( "##category", ImVec2( Width, Height ) ) )
			{
				Current = Index;
				ImGui::GetStateStorage()->SetInt( Id, Index );
				S.PlacementSearch.Empty();
			}
			ImGui::PopStyleColor();
			const ImVec2 Min = ImGui::GetItemRectMin(); // 行の左上。
			auto& Draw = *ImGui::GetWindowDrawList(); // 分類用の図と名前を表示する。
			ImGui::PushStyleColor( ImGuiCol_Text, bActive ? IM_COL32( 255, 255, 255, 255 ) : IM_COL32( 163, 163, 163, 255 ) );
			CategoryIcon( static_cast<EGroup>( Index ), Draw, ImVec2( Min.x + Width / 2, Min.y + Height * 0.5f ) );
			ImGui::PopStyleColor();
			ImGui::SetItemTooltip( "%s", Names[Index] );
			if ( ImGui::BeginPopupContextItem( "##categorymenu" ) )
			{
				if ( ImGui::MenuItem( Text( "ラベルを表示", "Show labels" ), nullptr, bLabels ) )
				{
					S.PlacementHistory.ToggleLabels();
				}
				ImGui::EndPopup();
			}
			ImGui::PopID();
		}
		if ( bLabels )
		{
			const char* Label = S.PlacementSearch.IsEmpty() ? Names[Current] : Text( "検索結果", "Results" ); // 絞り込み中だけ分類名を差し替える。
			ImGui::SetCursorPosX( ImGui::GetCursorPosX() + NMath::Max( 0.0f, ( Available - ImGui::CalcTextSize( Label ).x ) * 0.5f ) );
			ImGui::TextUnformatted( Label );
		}
		ImGui::Spacing();
		return static_cast<EGroup>( Current );
	}

	// 小さな一覧でも本体とレンズでカメラを区別する。
	void DrawCameraIcon( ImDrawList& Draw, ImVec2 Center )
	{
		const auto P = [Center]( float X, float Y ) { return ImVec2( Center.x + X, Center.y + Y ); }; // 縮小図内の位置。
		const ImU32 Body = IM_COL32( 158, 177, 196, 255 ); // 本体とレンズの金属部。
		Draw.AddRectFilled( P( -10, -5 ), P( 4, 6 ), Body, 2.0f );
		Draw.AddRectFilled( P( -8, -8 ), P( 0, -5 ), IM_COL32( 108, 125, 145, 255 ), 1.5f );
		Draw.AddQuadFilled( P( 5, -2 ), P( 11, -6 ), P( 11, 7 ), P( 5, 3 ), Body );
		Draw.AddRectFilled( P( -8, -3 ), P( 1, 3 ), IM_COL32( 57, 74, 89, 255 ), 1.0f );
		Draw.AddCircleFilled( P( -6, -1 ), 1.0f, IM_COL32( 112, 193, 240, 255 ) );
	}

	// 画面効果の範囲を、色の重なる箱で表す。
	void DrawVolumeIcon( ImDrawList& Draw, ImVec2 Center )
	{
		const auto P = [Center]( float X, float Y ) { return ImVec2( Center.x + X, Center.y + Y ); }; // 小さい箱の頂点を配置する。
		const ImU32 Edge = IM_COL32( 182, 196, 222, 255 ); // 外枠の色。
		Draw.AddQuadFilled( P( -10, -6 ), P( 0, -11 ), P( 10, -6 ), P( 0, -1 ), IM_COL32( 128, 162, 198, 165 ) );
		Draw.AddQuadFilled( P( -10, -6 ), P( 0, -1 ), P( 0, 11 ), P( -10, 6 ), IM_COL32( 147, 109, 181, 130 ) );
		Draw.AddQuadFilled( P( 0, -1 ), P( 10, -6 ), P( 10, 6 ), P( 0, 11 ), IM_COL32( 86, 134, 168, 118 ) );
		Draw.AddQuad( P( -10, -6 ), P( 0, -11 ), P( 10, -6 ), P( 0, -1 ), Edge );
		Draw.AddQuad( P( -10, 6 ), P( 0, 1 ), P( 10, 6 ), P( 0, 11 ), Edge );
		Draw.AddLine( P( -10, -6 ), P( -10, 6 ), Edge );
		Draw.AddLine( P( 10, -6 ), P( 10, 6 ), Edge );
		Draw.AddLine( P( 0, -1 ), P( 0, 11 ), Edge );
	}

	// クリックで置ける項目を選んだら真を返す。ドラッグ中は配置先で座標が決まるまで何も作らない。
	bool DrawEntry( FState& S, const FPlaceable& Actor )
	{
		using NEditorCulture::Text;
		const char* Name = Text( Actor.Japanese, Actor.Key ); // 表示言語が変わっても識別子は固定する。
		ImGui::PushID( Actor.Key );
		const float Width = NMath::Max( 50.0f, ImGui::GetContentRegionAvail().x ); // 一覧の右端までドラッグ可能。
		const ImVec2 Start = ImGui::GetCursorScreenPos(); // 行の描画基準。
		const float Height = NMath::Max( ImGui::GetFontSize() + 10.0f, 34.0f ); // アイコンが収まる行高。
		const bool bCamera = Actor.Group == EGroup::Basic && FString( Actor.Key ) == "Camera"; // カメラはクリックでも現在の視点へ置ける。
		const bool bVolume = Actor.Group == EGroup::Volumes; // 画面効果の領域を形状のメッシュと区別する。
		const bool bCanClick = bCamera || bVolume; // カメラは編集視点、ボリュームは画面中央の指す位置に置く。
		const bool bPressed = ImGui::InvisibleButton( "##place", ImVec2( Width, Height ), bCanClick ? ImGuiButtonFlags_EnableNav : 0 ); // ドラッグと区別して離したときだけ反応する。
		const bool bHover = ImGui::IsItemHovered(); // つかめる項目を明示する。
		auto& Draw = *ImGui::GetWindowDrawList(); // 左に縮小図、右に名前と説明の印を描く。
		Draw.AddRectFilled( Start, ImGui::GetItemRectMax(), bHover ? IM_COL32( 72, 77, 82, 255 ) : IM_COL32( 55, 55, 55, 255 ), 4 );
		Draw.AddRectFilled( Start, ImVec2( Start.x + 36, Start.y + Height ), IM_COL32( 31, 31, 31, 255 ), 4, ImDrawFlags_RoundLeft );
		Draw.AddRect( Start, ImGui::GetItemRectMax(), bHover ? IM_COL32( 95, 143, 186, 255 ) : IM_COL32( 62, 62, 62, 255 ), 4 );
		const ImVec2 Center( Start.x + 18, Start.y + Height * 0.5f ); // 各行で縮小図をそろえる。
		const bool bEmpty = Actor.Group == EGroup::Basic && FString( Actor.Key ) == "Actor"; // アクターは台座、トリガーは判定領域の輪で区別する。
		if ( bCamera )
		{
			DrawCameraIcon( Draw, Center );
		}
		else if ( bVolume )
		{
			DrawVolumeIcon( Draw, Center );
		}
		else if ( Actor.Group == EGroup::Basic )
		{
			if ( bEmpty )
			{
				Draw.AddRectFilledMultiColor( ImVec2( Center.x - 11, Center.y + 6 ), ImVec2( Center.x + 11, Center.y + 12 ), IM_COL32( 85, 85, 85, 255 ), IM_COL32( 73, 73, 73, 255 ), IM_COL32( 177, 177, 177, 255 ), IM_COL32( 215, 215, 215, 255 ) );
			}
			else
			{
				Draw.AddEllipse( ImVec2( Center.x, Center.y + 6 ), ImVec2( 12, 5 ), IM_COL32( 160, 160, 160, 255 ) );
			}
		}
		if ( !bCamera && !bVolume )
		{
			DrawPrimitiveIcon( Draw, ImVec2( Center.x, Center.y - ( Actor.Group == EGroup::Basic ? 2.0f : 0.0f ) ), bEmpty ? EEditMeshPrimitive::Sphere : Actor.Shape );
		}
		const float LabelX = Start.x + 43; // 縮小図との余白を揃える。
		const bool bHelp = Width > 70 && bHover && ImGui::GetIO().MousePos.x >= Start.x + Width - 21.0f; // 説明の印をクリックしても配置しない。
		if ( Width > 70 )
		{
			Draw.PushClipRect( ImVec2( LabelX, Start.y ), ImVec2( Start.x + Width - 24, Start.y + Height ), true );
			Draw.AddText( ImVec2( LabelX, Center.y - ImGui::GetFontSize() * 0.5f ), IM_COL32( 218, 218, 218, 255 ), Name );
			Draw.PopClipRect();
			const ImVec2 Help( Start.x + Width - 13.0f, Center.y ); // 説明は印の上でのみ表示する。
			const ImU32 Ink = bHelp ? IM_COL32( 245, 245, 245, 255 ) : IM_COL32( 169, 169, 169, 255 ); // 説明を表示中の印を明るくする。
			Draw.AddCircle( Help, 6, Ink, 20, 1.2f );
			Draw.AddText( ImGui::GetFont(), 11, ImVec2( Help.x - 2.5f, Help.y - 5.5f ), Ink, "?" );
			if ( bHelp )
			{
				const char* Detail = Text( "編集可能なメッシュ", "Editable mesh" ); // 種類に合わせて操作を案内する。
				if ( bCamera )
				{
					Detail = Text( "クリックで現在の視点に配置", "Click to place at current view" );
				}
				else if ( bVolume )
				{
					Detail = Text( "画面効果がかかる範囲", "Post process region" );
				}
				else if ( Actor.Group == EGroup::Basic )
				{
					Detail = bEmpty ? Text( "空のオブジェクト", "Empty object" ) : Text( "重なりを検出する領域", "Overlap trigger" );
				}
				ImGui::SetTooltip( "%s  /  %s", Name, Detail );
			}
			else if ( bHover && ImGui::CalcTextSize( Name ).x > Width - 67 )
			{
				ImGui::SetTooltip( "%s", Name );
			}
		}
		if ( bHover )
		{
			ImGui::SetMouseCursor( ImGuiMouseCursor_Hand );
		}
		if ( ImGui::BeginDragDropSource() )
		{
			const FString Key( Actor.Key ); // ImGui は終端も含めて値をコピーする。
			ImGui::SetDragDropPayload( NWorldEditorUI::PlacementPayloadType, *Key, Key.Len() + 1 );
			ImGui::TextUnformatted( Name );
			ImGui::EndDragDropSource();
		}
		if ( ImGui::BeginPopupContextItem( "##favorites" ) )
		{
			const bool bFavorite = S.PlacementHistory.IsFavorite( Actor.Key ); // 右クリックからお気に入りを切り替える。
			if ( ImGui::MenuItem( bFavorite ? Text( "お気に入りから削除", "Remove from favorites" ) : Text( "お気に入りに追加", "Add to favorites" ) ) )
			{
				S.PlacementHistory.ToggleFavorite( Actor.Key );
			}
			ImGui::EndPopup();
		}
		ImGui::PopID();
		return bCanClick && bPressed && !bHelp && !ImGui::GetDragDropPayload();
	}
}

const char* NWorldEditorUI::GetPlacementLabel( const FString& Key )
{
	const auto* Actor = FindActor( Key ); // 古い種類のドラッグは無視する。
	return Actor ? NEditorCulture::Text( Actor->Japanese, Actor->Key ) : "";
}

bool NWorldEditorUI::PlaceActor( FWorldEditorState& S, const FString& Key, const FVector3& Position )
{
	const auto* Actor = FindActor( Key ); // 登録した項目だけを配置できる。
	if ( !Actor )
	{
		return false;
	}
	if ( S.Session.IsMeshEditing() )
	{
		S.Session.EndMeshEdit();
	}
	int32 Id = WorldNoId; // 選択と元に戻す操作は既存の編集セッションが受け持つ。
	if ( Actor->Group == EGroup::Volumes )
	{
		Id = CreatePostProcessVolumeAt( S, Position );
	}
	else if ( Actor->Group != EGroup::Basic )
	{
		Id = S.Session.CreateMesh( Actor->Shape, Position );
	}
	else if ( Key == "Camera" )
	{
		Id = CreateCameraAt( S, Position );
	}
	else if ( Key == "Actor" )
	{
		Id = S.Session.CreateEmpty( Position );
	}
	else
	{
		Id = S.Session.CreateCollider( Actor->Shape == EEditMeshPrimitive::Sphere ? EWorldColliderShape::Sphere : EWorldColliderShape::Box, true, Position );
	}
	if ( Id != WorldNoId )
	{
		S.PlacementHistory.Record( Key );
	}
	return Id != WorldNoId;
}

void NWorldEditorUI::DrawPlacement( FWorldEditorState& S )
{
	using NEditorCulture::Text;
	if ( !BeginPanel( S, Text( "アクターを配置###PlaceActors", "Place Actors###PlaceActors" ), &S.bShowPlacement, 0.01f, 0.05f, 0.23f, 0.82f ) )
	{
		return;
	}
	if ( const auto* Assets = GetAssets() )
	{
		S.PlacementHistory.Load( Assets->GetRootDirectory() );
	}
	ImGui::PushStyleVar( ImGuiStyleVar_FramePadding, ImVec2( 21, 1 ) );
	ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding, 10.0f );
	ImGui::PushStyleColor( ImGuiCol_FrameBg, IM_COL32( 15, 15, 15, 255 ) );
	ImGui::SetNextItemWidth( -FLT_MIN );
	NDebugUI::InputStringWithHint( "##classes", Text( "クラスの検索", "Search Classes" ), S.PlacementSearch );
	const ImVec2 Lens( ImGui::GetItemRectMin().x + 9.5f, ImGui::GetItemRectMin().y + ImGui::GetItemRectSize().y * 0.5f - 1 ); // 検索欄の虫眼鏡。
	ImGui::GetWindowDrawList()->AddCircle( Lens, 4, IM_COL32( 159, 159, 159, 255 ), 16, 1.2f );
	ImGui::GetWindowDrawList()->AddLine( ImVec2( Lens.x + 3, Lens.y + 3 ), ImVec2( Lens.x + 6, Lens.y + 6 ), IM_COL32( 159, 159, 159, 255 ), 1.5f );
	ImGui::PopStyleColor();
	ImGui::PopStyleVar( 2 );
	const EGroup Group = DrawCategories( S ); // 検索入力中はすべての種類が対象になる。
	const FPlaceable* Clicked = nullptr; // 「最近」の走査を終えてから配置履歴を更新する。
	const FString Search = S.PlacementSearch.Replace( " ", "" ); // アクターの表示名とクラス名を同じ検索で扱う。
	if ( ImGui::BeginChild( "##classeslist" ) )
	{
		if ( Group == EGroup::Recent && S.PlacementSearch.IsEmpty() )
		{
			for ( const auto& Key : S.PlacementHistory.GetRecent() )
			{
				if ( const auto* Actor = FindActor( Key ) )
				{
					if ( DrawEntry( S, *Actor ) )
					{
						Clicked = Actor;
					}
				}
			}
		}
		else
		{
			for ( const auto& Actor : Actors )
			{
				const bool bMatches = S.PlacementSearch.IsEmpty() ? ( Group == EGroup::All || Group == Actor.Group || ( Group == EGroup::Favorites && S.PlacementHistory.IsFavorite( Actor.Key ) ) ) : ( FString( Actor.Key ).Replace( " ", "" ).Contains( Search, ESearchCase::IgnoreCase ) || FString( Actor.Japanese ).Contains( Search ) ); // 表示言語によらず日英どちらでも絞り込める。
				if ( bMatches && DrawEntry( S, Actor ) )
				{
					Clicked = &Actor;
				}
			}
		}
	}
	ImGui::EndChild();
	ImGui::End();
	if ( Clicked && Clicked->Group == EGroup::Volumes )
	{
		PlaceActor( S, Clicked->Key, GetViewCenterPlacement( S ) );
	}
	else if ( Clicked )
	{
		CreateCameraAtView( S );
	}
}
