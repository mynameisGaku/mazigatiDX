// SPDX-License-Identifier: MIT
#include "Library/DebugUI/Common/EditorCulture.h"
#include "AssetBrowser.h"
#include "AssetCreation.h"

#include "Library/Core/Interfaces/Platform/IPlatformFileSystem.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/Framework/Asset/AssetReferences.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Loading/AssetPathResolver.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/World/Editor/EditorPlacement.h"
#include "Library/Framework/World/Runtime/WorldProperty.h"
#include "Library/Math/MathUtils.h"
#include "Library/Platform/System/FileSystem.h"
#include "VendorModules/ImGui/imgui.h"

namespace
{
	struct FKindInfo
	{
		const char* Extension;
		EAssetBrowserKind Kind;
	};

	constexpr FKindInfo KindTable[] =
	{
		{ ".gxsprite", EAssetBrowserKind::SpriteSheet },
		{ ".gxmodelanim", EAssetBrowserKind::ModelAnimation },
		{ ".gxworld", EAssetBrowserKind::World },
		{ ".gxeffect", EAssetBrowserKind::Effect },
		{ ".gxmaterial", EAssetBrowserKind::Material },
		{ ".gxmaterialinstance", EAssetBrowserKind::MaterialInstance },
		{ ".gxblackboard", EAssetBrowserKind::Blackboard },
		{ ".gxstate", EAssetBrowserKind::StateMachine },
		{ ".gxbt", EAssetBrowserKind::BehaviorTree },
		{ ".gxparts", EAssetBrowserKind::PartsCatalog },
		{ ".png", EAssetBrowserKind::Texture },
		{ ".jpg", EAssetBrowserKind::Texture },
		{ ".jpeg", EAssetBrowserKind::Texture },
		{ ".bmp", EAssetBrowserKind::Texture },
		{ ".tga", EAssetBrowserKind::Texture },
		{ ".dds", EAssetBrowserKind::Texture },
		{ ".mv1", EAssetBrowserKind::Model },
		{ ".wav", EAssetBrowserKind::Sound },
		{ ".ogg", EAssetBrowserKind::Sound },
		{ ".mp3", EAssetBrowserKind::Sound },
	};

	ImVec4 KindColor( EAssetBrowserKind Kind )
	{
		switch ( Kind )
		{
		case EAssetBrowserKind::SpriteSheet:
			return ImVec4( 0.55f, 0.85f, 0.55f, 1.0f );
		case EAssetBrowserKind::ModelAnimation:
			return ImVec4( 0.95f, 0.75f, 0.45f, 1.0f );
		case EAssetBrowserKind::World:
			return ImVec4( 0.55f, 0.75f, 1.0f, 1.0f );
		case EAssetBrowserKind::Effect:
			return ImVec4( 0.95f, 0.6f, 0.9f, 1.0f );
		case EAssetBrowserKind::MaterialInstance:
		case EAssetBrowserKind::Material:
			return ImVec4( 0.25f, 0.75f, 0.25f, 1.0f );
		case EAssetBrowserKind::Blackboard:
			return ImVec4( 0.28f, 0.80f, 0.70f, 1.0f );
		case EAssetBrowserKind::StateMachine:
			return ImVec4( 1.0f, 0.67f, 0.27f, 1.0f );
		case EAssetBrowserKind::BehaviorTree:
			return ImVec4( 0.68f, 0.56f, 1.0f, 1.0f );
		case EAssetBrowserKind::PartsCatalog:
			return ImVec4( 0.95f, 0.9f, 0.45f, 1.0f );
		case EAssetBrowserKind::Texture:
			return ImVec4( 0.40f, 0.77f, 0.95f, 1.0f );
		case EAssetBrowserKind::Model:
			return ImVec4( 0.39f, 0.62f, 0.95f, 1.0f );
		case EAssetBrowserKind::Sound:
			return ImVec4( 0.46f, 0.86f, 0.38f, 1.0f );
		default:
			return ImVec4( 0.6f, 0.62f, 0.68f, 1.0f );
		}
	}

	// アセットの種類を表す。外部の画像を読み込まず、中央を原点にした約 40 ピクセルの絵を描く。
	void DrawAssetIcon( ImDrawList& Draw, EAssetBrowserKind Kind, ImVec2 Center )
	{
		const auto Point = [Center]( float X, float Y ) { return ImVec2( Center.x + X, Center.y + Y ); }; // タイル内の座標を画面の位置へ移す。
		const ImU32 Color = ImGui::GetColorU32( KindColor( Kind ) ); // 種類別の線と塗り。
		const ImU32 Dim = ImGui::GetColorU32( Color, 0.48f ); // 奥側の面や補助線。
		const ImU32 Wash = ImGui::GetColorU32( Color, 0.15f ); // 輪郭の内側の薄い色。
		const ImU32 Ink = ImGui::GetColorU32( IM_COL32( 25, 28, 33, 255 ) ); // 図形の切り抜き。
		const auto Line = [&]( float X0, float Y0, float X1, float Y1 ) { Draw.AddLine( Point( X0, Y0 ), Point( X1, Y1 ), Color, 2.0f ); }; // 小さな図形でも同じ太さを保つ。
		switch ( Kind )
		{
		case EAssetBrowserKind::MaterialInstance:
		case EAssetBrowserKind::Material:
			// 球の陰影を示す。プレビュー用の材質や GPU 資源は一覧の行ごとに作らない。
			Draw.AddCircleFilled( Center, 18.0f, Ink );
			Draw.AddCircleFilled( Center, 18.0f, Dim );
			Draw.AddCircleFilled( Point( -2, -3 ), 14.0f, Color );
			Draw.AddCircleFilled( Point( -6, -8 ), 8.0f, ImGui::GetColorU32( IM_COL32( 255, 255, 255, 74 ) ) );
			Draw.AddCircleFilled( Point( -7, -9 ), 3.0f, ImGui::GetColorU32( IM_COL32( 255, 255, 255, 196 ) ) );
			Draw.AddCircle( Center, 18.0f, Color );
			break;
		case EAssetBrowserKind::Blackboard:
			Draw.AddRectFilled( Point( -17, -16 ), Point( 17, 16 ), Wash, 3.0f );
			Draw.AddRect( Point( -17, -16 ), Point( 17, 16 ), Color, 3.0f, 2.0f );
			for ( int32 Row = -1; Row <= 1; ++Row )
			{
				const float Y = 8.0f * static_cast<float>( Row ); // 設定値を示す三本のつまみ。
				const float X = Row == 0 ? 5.0f : ( Row < 0 ? -3.0f : -7.0f ); // つまみの左右の位置。
				Draw.AddLine( Point( -11, Y ), Point( 11, Y ), Dim, 2.0f );
				Draw.AddCircleFilled( Point( X, Y ), 2.8f, Color );
			}
			break;
		case EAssetBrowserKind::BehaviorTree:
			Line( 0, -10, 0, 9 );
			Line( -15, 0, 15, 0 );
			Draw.AddRectFilled( Point( -7, -17 ), Point( 7, -8 ), Color, 2.0f );
			for ( int32 Column = -1; Column <= 1; ++Column )
			{
				const float X = 15.0f * static_cast<float>( Column ); // 根から分岐する三つの処理。
				Line( X, 0, X, 8 );
				Draw.AddRectFilled( Point( X - 5, 8 ), Point( X + 5, 17 ), Color, 2.0f );
			}
			break;
		case EAssetBrowserKind::StateMachine:
			Line( -12, 5, -12, -9 );
			Line( -12, -9, 3, -9 );
			Draw.AddTriangleFilled( Point( 1, -14 ), Point( 8, -9 ), Point( 1, -4 ), Color );
			Line( 12, -5, 12, 9 );
			Line( 12, 9, -3, 9 );
			Draw.AddTriangleFilled( Point( -1, 4 ), Point( -8, 9 ), Point( -1, 14 ), Color );
			Draw.AddCircleFilled( Point( -12, 9 ), 6, Color );
			Draw.AddCircleFilled( Point( 12, -9 ), 6, Color );
			break;
		case EAssetBrowserKind::Model:
			Draw.AddQuadFilled( Point( 0, -20 ), Point( 18, -10 ), Point( 0, 0 ), Point( -18, -10 ), Color );
			Draw.AddQuadFilled( Point( -18, -8 ), Point( -1, 2 ), Point( -1, 20 ), Point( -18, 10 ), ImGui::GetColorU32( Color, 0.75f ) );
			Draw.AddQuadFilled( Point( 1, 2 ), Point( 18, -8 ), Point( 18, 10 ), Point( 1, 20 ), Dim );
			break;
		case EAssetBrowserKind::World:
			Draw.AddCircleFilled( Center, 18, Wash );
			Draw.AddCircle( Center, 18, Color, 32, 2.0f );
			Draw.AddEllipse( Center, ImVec2( 8, 18 ), Color, 0.0f, 28, 1.8f );
			Draw.AddEllipse( Center, ImVec2( 18, 6 ), Color, 0.0f, 28, 1.8f );
			break;
		case EAssetBrowserKind::Texture:
			Draw.AddRectFilled( Point( -20, -15 ), Point( 20, 15 ), Wash, 3.0f );
			Draw.AddRect( Point( -20, -15 ), Point( 20, 15 ), Color, 3.0f, 2.0f );
			Draw.AddCircleFilled( Point( 10, -6 ), 3.5f, Color );
			Draw.AddTriangleFilled( Point( -16, 11 ), Point( -5, -7 ), Point( 6, 11 ), Color );
			Draw.AddTriangleFilled( Point( -1, 11 ), Point( 8, 0 ), Point( 16, 11 ), Dim );
			break;
		case EAssetBrowserKind::Sound:
		{
			constexpr float Heights[] = { 4, 10, 17, 8, 14, 7, 3 }; // 波形の棒の半分の長さ。
			for ( int32 Bar = 0; Bar < 7; ++Bar )
			{
				const float X = 6.0f * static_cast<float>( Bar - 3 ); // 中央の棒を原点にそろえる。
				Draw.AddRectFilled( Point( X - 1.8f, -Heights[Bar] ), Point( X + 1.8f, Heights[Bar] ), Color, 1.8f );
			}
			break;
		}
		case EAssetBrowserKind::Effect:
		{
			const auto Spark = [&]( float X, float Y, float Radius ) // 四つの頂点を持つ光芒。
			{
				const float Core = Radius * 0.28f; // 光の中心の幅。
				Draw.AddQuadFilled( Point( X, Y - Radius ), Point( X + Core, Y ), Point( X, Y + Radius ), Point( X - Core, Y ), Color );
				Draw.AddQuadFilled( Point( X - Radius, Y ), Point( X, Y - Core ), Point( X + Radius, Y ), Point( X, Y + Core ), Color );
			};
			Spark( -4, 2, 17 );
			Spark( 11, -12, 8 );
			Spark( 12, 12, 5 );
			break;
		}
		case EAssetBrowserKind::ModelAnimation:
			Draw.AddRectFilled( Point( -19, -15 ), Point( 19, 15 ), Color, 3.0f );
			Draw.AddRectFilled( Point( -13, -13 ), Point( 13, 13 ), Ink );
			Draw.AddTriangleFilled( Point( -5, -8 ), Point( 8, 0 ), Point( -5, 8 ), Color );
			for ( int32 Row = -2; Row <= 2; ++Row )
			{
				const float Y = static_cast<float>( Row ) * 5.0f; // フィルム両端の穴。
				Draw.AddRectFilled( Point( -18, Y - 1.5f ), Point( -15, Y + 1.5f ), Ink );
				Draw.AddRectFilled( Point( 15, Y - 1.5f ), Point( 18, Y + 1.5f ), Ink );
			}
			break;
		case EAssetBrowserKind::SpriteSheet:
		case EAssetBrowserKind::PartsCatalog:
			for ( int32 Cell = 0; Cell < 4; ++Cell )
			{
				const float X = static_cast<float>( Cell % 2 ) * 19.0f - 17.0f; // パーツの列。
				const float Y = static_cast<float>( Cell / 2 ) * 19.0f - 17.0f; // パーツの行。
				Draw.AddRectFilled( Point( X, Y ), Point( X + 15, Y + 15 ), Cell == 3 ? Dim : Color, 2.0f );
			}
			break;
		}
	}

	// UTF-8 の文字境界を守って一行に収める。足りない幅に合わせて末尾に省略記号を置く。
	void DrawTileLabel( ImDrawList& Draw, ImVec2 Pos, float Width, float Size, ImU32 Color, const char* Begin, const char* End = nullptr )
	{
		ImFont* Font = ImGui::GetFont(); // 現在の日本語フォント。
		if ( Font->CalcTextSizeA( Size, FLT_MAX, 0.0f, Begin, End ).x <= Width )
		{
			Draw.AddText( Font, Size, Pos, Color, Begin, End );
			return;
		}
		const float Dots = Font->CalcTextSizeA( Size, FLT_MAX, 0.0f, "..." ).x; // 末尾に残す幅。
		if ( Width >= Dots )
		{
			const char* Cut = Begin; // 最初に表示できない文字の先頭。
			const float Used = Font->CalcTextSizeA( Size, Width - Dots, 0.0f, Begin, End, &Cut ).x; // 切り詰めた本文の幅。
			Draw.AddText( Font, Size, Pos, Color, Begin, Cut );
			Draw.AddText( Font, Size, ImVec2( Pos.x + Used, Pos.y ), Color, "..." );
		}
	}

	// 画像ファイルを読み込まずに種類、ファイル名、選択状態を示す。選択操作があれば真。
	bool DrawAssetTile( const FAssetBrowserEntry& Entry, ImVec2 Size, bool bSelected )
	{
		const ImVec2 Min = ImGui::GetCursorScreenPos(); // タイルの左上。
		const bool bPressed = ImGui::InvisibleButton( "##tile", Size, ImGuiButtonFlags_EnableNav ); // クリックとキー操作の対象。
		if ( !ImGui::IsItemVisible() )
		{
			return bPressed;
		}
		const bool bHover = ImGui::IsItemHovered(); // 左クリックを離す前の二度押しも拾う。
		const bool bActive = ImGui::IsItemActive(); // 押している間は選択と同じ色にする。
		const bool bEmphasis = bSelected || bActive; // 下部の背景と枠を強調する。
		const ImVec2 Max = ImGui::GetItemRectMax(); // タイルの右下。
		const float Stripe = Max.y - 44.0f; // アイコンとラベルを分ける種類別の色帯。
		const ImU32 Accent = ImGui::GetColorU32( KindColor( Entry.Kind ) ); // アイコンと共通の種類色。
		const ImU32 Outline = ImGui::GetColorU32( bEmphasis ? IM_COL32( 65, 154, 246, 255 ) : ( bHover || ImGui::IsItemFocused() ? IM_COL32( 160, 178, 199, 255 ) : IM_COL32( 12, 14, 17, 255 ) ) ); // 選択とホバーの違いを示す外枠。
		const ImU32 Caption = ImGui::GetColorU32( bEmphasis ? IM_COL32( 24, 86, 146, 255 ) : ( bHover ? IM_COL32( 65, 68, 75, 255 ) : IM_COL32( 45, 47, 53, 255 ) ) ); // 名前を読むための下地。
		ImDrawList& Draw = *ImGui::GetWindowDrawList(); // 子ウィンドウの表示範囲内に描く。
		Draw.PushClipRect( Min, Max, true );
		Draw.AddRectFilled( Min, Max, Caption, 2.0f );
		const ImU32 Top = ImGui::GetColorU32( bHover ? IM_COL32( 49, 53, 60, 255 ) : IM_COL32( 35, 38, 43, 255 ) ); // 上から下へわずかに暗くする。
		const ImU32 Bottom = ImGui::GetColorU32( IM_COL32( 21, 23, 27, 255 ) ); // アイコンの背景の下端。
		Draw.AddRectFilledMultiColor( Min, ImVec2( Max.x, Stripe ), Top, Top, Bottom, Bottom );
		DrawAssetIcon( Draw, Entry.Kind, ImVec2( NMath::Floor( ( Min.x + Max.x ) * 0.5f ), NMath::Floor( ( Min.y + Stripe ) * 0.5f ) ) );
		Draw.AddRectFilled( ImVec2( Min.x, Stripe ), ImVec2( Max.x, Stripe + 3.0f ), Accent );
		const char* Path = UI_TEXT( Entry.Path ); // 絶対パスを組み立てず相対パスから表示名を取り出す。
		const char* Name = Path; // 末尾のディレクトリ区切りの次。
		const char* End = Path + Entry.Path.Len(); // ファイル名から除く拡張子の先頭。
		for ( const char* Cursor = End; Cursor > Path; )
		{
			--Cursor;
			if ( *Cursor == '/' || *Cursor == '\\' )
			{
				Name = Cursor + 1;
				break;
			}
			if ( *Cursor == '.' && End == Path + Entry.Path.Len() )
			{
				End = Cursor;
			}
		}
		DrawTileLabel( Draw, ImVec2( Min.x + 7, Stripe + 7 ), Size.x - 14, NMath::Min( ImGui::GetFontSize(), 16.0f ), ImGui::GetColorU32( ImGuiCol_Text ), Name, End > Name ? End : nullptr );
		DrawTileLabel( Draw, ImVec2( Min.x + 7, Stripe + 25 ), Size.x - 14, NMath::Min( ImGui::GetFontSize(), 13.0f ), ImGui::GetColorU32( bEmphasis ? IM_COL32( 207, 229, 249, 255 ) : IM_COL32( 173, 177, 188, 255 ) ), NDebugUI::ToString( Entry.Kind ) );
		Draw.AddRect( Min, Max, Outline, 2.0f, bEmphasis ? 2.0f : 1.0f );
		Draw.PopClipRect();
		return bPressed || ( bHover && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) );
	}

	// 検索欄の右端で二つの表示方式を切り替える。選択中のボタンに背景色を付ける。
	bool DrawViewButton( const char* Label, bool bGrid, bool bCurrent, float Width )
	{
		const float Height = ImGui::GetFrameHeight(); // 検索欄と同じ高さにする。
		const ImVec2 Min = ImGui::GetCursorScreenPos(); // 表示方式の絵の基準位置。
		ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( bCurrent ? ImGuiCol_HeaderActive : ImGuiCol_FrameBg ) );
		ImGui::PushID( Label );
		const bool bPressed = ImGui::Button( "##view", ImVec2( Width, Height ) ); // 文字と絵は描画リストに追加する。
		ImGui::PopID();
		ImGui::PopStyleColor();
		ImDrawList& Draw = *ImGui::GetWindowDrawList(); // 表示されているウィンドウの描画先。
		const ImU32 Color = ImGui::GetColorU32( bCurrent || ImGui::IsItemHovered() ? ImGuiCol_Text : ImGuiCol_TextDisabled ); // 選択中の表示を明るくする。
		const float X = Min.x + 8; // アイコンの左端。
		const float Y = NMath::Floor( Min.y + Height * 0.5f ); // 垂直方向の中央。
		const int32 Count = bGrid ? 4 : 3; // 田の字と三行のリストを描き分ける。
		for ( int32 Index = 0; Index < Count; ++Index )
		{
			const float Left = bGrid ? X + 7.0f * static_cast<float>( Index % 2 ) : X; // 左右の列。
			const float Top = bGrid ? Y - 6 + 7.0f * static_cast<float>( Index / 2 ) : Y - 6 + 5.0f * static_cast<float>( Index ); // 各行の上端。
			Draw.AddRectFilled( ImVec2( Left, Top ), ImVec2( Left + ( bGrid ? 5.0f : 12.0f ), Top + ( bGrid ? 5.0f : 2.0f ) ), Color );
		}
		Draw.AddText( ImVec2( X + 18, Y - ImGui::GetFontSize() * 0.5f ), Color, Label );
		return bPressed;
	}

	constexpr char EnginePrefix[] = "Engine:/"; // 参照に使うパスをプロジェクト内の同名フォルダーと区別する。
	constexpr char EngineDisplayName[] = "EngineContent"; // ツリーと現在地に表示する配布フォルダーの名前。

	// エンジンから配布した素材とフォルダーは、一覧から変更しない。
	bool IsEngineAsset( const FString& Path )
	{
		return Path.StartsWith( EnginePrefix, ESearchCase::IgnoreCase );
	}

	// 空のパスはプロジェクト側のルート。EngineContent はその外側に並ぶ。
	bool IsInFolder( const FString& Path, const FString& Folder )
	{
		return Folder.IsEmpty() ? !IsEngineAsset( Path ) : Path.StartsWith( Folder );
	}

	// 開く操作とファイルの変更に共通の条件。読み取り専用でもドラッグとパスのコピーは使える。
	bool CanEditAsset( const FAssetBrowserEntry& Entry )
	{
		return !IsEngineAsset( Entry.Path ) && NDebugUI::HasEditor( Entry.Kind );
	}

	// 種類と編集の可否を使って、この項目が選択中の分類に入るかを返す。
	bool InCategory( int32 Category, const FAssetBrowserEntry& Entry )
	{
		const EAssetBrowserKind Kind = Entry.Kind; // 同梱素材も種類別の一覧では通常のファイルと同じ扱い。
		switch ( Category )
		{
		case 0:
			return true;
		case 1:
			return CanEditAsset( Entry );
		case 2:
			return Kind == EAssetBrowserKind::SpriteSheet;
		case 3:
			return Kind == EAssetBrowserKind::ModelAnimation;
		case 4:
			return Kind == EAssetBrowserKind::World;
		case 5:
			return Kind == EAssetBrowserKind::Effect;
		case 6:
			return Kind == EAssetBrowserKind::Blackboard || Kind == EAssetBrowserKind::StateMachine || Kind == EAssetBrowserKind::BehaviorTree || Kind == EAssetBrowserKind::PartsCatalog;
		case 7:
			return Kind == EAssetBrowserKind::Texture;
		case 8:
			return Kind == EAssetBrowserKind::Model;
		case 9:
			return Kind == EAssetBrowserKind::Sound;
		case 10:
			return Kind == EAssetBrowserKind::Material || Kind == EAssetBrowserKind::MaterialInstance;
		default:
			return false;
		}
	}

	// フォルダー名の末尾に区切りを付け、同じ文字で始まる兄弟を区別する。
	FString AssetFolder( const FString& AssetPath )
	{
		return AssetPath.Left( AssetPath.FindLast( "/" ) + 1 );
	}

	// 新しい場所を選ぶと進む履歴を破棄する。検索条件はフォルダー間で引き継ぐ。
	void Navigate( FAssetBrowserState& State, const FString& Folder )
	{
		if ( State.Folder == Folder )
		{
			return;
		}
		if ( State.Back.Num() >= 64 )
		{
			State.Back.RemoveAt( 0 );
		}
		State.Back.Add( State.Folder );
		State.Forward.Reset();
		State.Folder = Folder;
		State.bRevealFolder = true;
	}

	// 一覧にあるフォルダーだけを履歴から復元する。削除された場所は読み飛ばす。
	void DrawHistoryButton( FAssetBrowserState& State, bool bBack )
	{
		auto& From = bBack ? State.Back : State.Forward; // 移動前に調べる側。
		auto& To = bBack ? State.Forward : State.Back; // 戻れるよう現在位置を残す側。
		while ( !From.IsEmpty() && ( From.Last() == State.Folder || State.Folders.Find( From.Last() ) == INDEX_NONE ) )
		{
			From.Pop();
		}
		ImGui::BeginDisabled( From.IsEmpty() );
		const float Side = ImGui::GetFrameHeight(); // 丸い矢印のクリック領域。
		if ( ImGui::InvisibleButton( bBack ? "##historyback" : "##historynext", ImVec2( Side, Side ), ImGuiButtonFlags_EnableNav ) )
		{
			To.Add( State.Folder );
			State.Folder = From.Pop();
			State.bRevealFolder = true;
		}
		const ImVec2 Min = ImGui::GetItemRectMin(); // ボタン左上。
		const ImVec2 C( Min.x + Side * 0.5f, Min.y + Side * 0.5f ); // 矢印の中心。
		const float D = bBack ? -1.0f : 1.0f; // 進む場合は左右反転する。
		const ImU32 Color = ImGui::GetColorU32( ImGui::IsItemHovered() ? ImGuiCol_Text : ImGuiCol_TextDisabled ); // ポインターを重ねると明るくする。
		auto& Draw = *ImGui::GetWindowDrawList(); // フォントに依存しない矢印。
		Draw.AddCircle( C, 7.5f, Color, 16 );
		Draw.AddLine( ImVec2( C.x - 4, C.y ), ImVec2( C.x + 4, C.y ), Color, 1.5f );
		Draw.AddLine( ImVec2( C.x + D * 4, C.y ), ImVec2( C.x, C.y - 4 ), Color, 1.5f );
		Draw.AddLine( ImVec2( C.x + D * 4, C.y ), ImVec2( C.x, C.y + 4 ), Color, 1.5f );
		ImGui::SetItemTooltip( "%s", bBack ? NEditorCulture::Text( "戻る", "Back" ) : NEditorCulture::Text( "進む", "Forward" ) );
		ImGui::EndDisabled();
	}

	// 右クリックしたフォルダーまたは現在地を親にして、重複しない名前を提案する。
	void RequestNewFolder( FAssetBrowserState& State, const FString& Parent )
	{
		if ( IsEngineAsset( Parent ) )
		{
			return;
		}
		State.NewFolderParent = Parent;
		State.NewFolderError.Empty();
		State.NewFolderName.Empty();
		State.bRequestNewFolder = true;
		for ( int32 Number = 0; Number < 1000; ++Number )
		{
			const FString Name = Number == 0 ? FString( "NewFolder" ) : FString( "NewFolder" ) + FString::FromInt( Number ); // 既存の名前には連番を付ける。
			const FString Full = State.ScannedRoot / ( Parent + Name ); // ファイル名との重複も避ける。
			if ( !NFileSystem::DirectoryExists( Full ) && !NFileSystem::FileExists( Full ) )
			{
				State.NewFolderName = Name;
				break;
			}
		}
	}

	// 一覧の走査元だけを使う。更新待ちで消えた項目を別の場所の同名ファイルで代用しない。
	FString ResolveBrowserLocation( const FAssetBrowserState& State, const FString& Path, bool bSelectFile )
	{
		FString Relative = Path; // 組み込み素材では Engine:/ を取り除く。
		const FString& Root = CAssetPathResolver::IsEnginePath( Path, &Relative ) ? State.ScannedEngineRoot : State.ScannedRoot; // 一覧に表示した実際の起点。
		const auto& Files = NFileSystem::GetPlatformFileSystem(); // クリック直前までの削除やフォルダーの置き換えを確認する。
		if ( Root.IsEmpty() || !Files.DirectoryExists( Root ) || ( bSelectFile && Relative.IsEmpty() ) )
		{
			return FString();
		}
		FString Location = Root; // ツリーの先頭やルートの余白では起点そのものを開く。
		const auto Parts = Relative.ParseIntoArray( "/" ); // フォルダーの末尾の区切りは除く。
		for ( int32 Index = 0; Index < Parts.Num(); ++Index )
		{
			const auto& Name = Parts[Index]; // 一階層ずつ調べて、親へ戻る名前やリンクを通らない。
			if ( !CAssetPathResolver::IsValidName( Name ) )
			{
				return FString();
			}
			Location = Location / Name;
			const bool bFile = bSelectFile && Index + 1 == Parts.Num(); // ファイルを選ぶ場合も途中はフォルダー。
			if ( !( bFile ? Files.FileExists( Location ) : Files.IsDirectDirectory( Location ) ) )
			{
				return FString();
			}
		}
		return Files.GetFullPath( Location );
	}

	// 固定タブとドロワーで同じ項目を使う。素材の編集可否とは独立して保存場所を表示する。
	void DrawShowInFileManager( FAssetBrowserState& State, const FString& Path, bool bSelectFile )
	{
		if ( !ImGui::MenuItem( NEditorCulture::Text( "エクスプローラーで開く", "Show in Explorer" ) ) )
		{
			return;
		}
		const FString Location = ResolveBrowserLocation( State, Path, bSelectFile ); // 検索中も現在地ではなく右クリックした素材の場所。
		const bool bOpened = !Location.IsEmpty() && ( State.OnShowInFileManager ? State.OnShowInFileManager( Location, bSelectFile ) : NFileSystem::GetPlatformFileSystem().ShowInFileManager( Location, bSelectFile ) ); // OS の操作は選択が確定した時だけ実行する。
		State.bStatusIsError = !bOpened;
		State.StatusMessage = bOpened ? FString() : FString( NEditorCulture::Text( "保存場所を開けません  ", "Cannot show location  " ) ) + Path;
	}

	// 余白は現在地、ツリーは右クリックしたフォルダーを使う。組み込み素材の場所では作成を許可しない。
	void DrawFolderMenu( FAssetBrowserState& State, const FString& Parent, bool bBlank )
	{
		if ( bBlank ? ImGui::BeginPopupContextWindow( "##foldercontext", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems ) : ImGui::BeginPopupContextItem() )
		{
			if ( !IsEngineAsset( Parent ) && ImGui::MenuItem( NEditorCulture::Text( "新規フォルダー", "New Folder" ), "Ctrl+Shift+N" ) )
			{
				RequestNewFolder( State, Parent );
			}
			DrawShowInFileManager( State, Parent, false );
			ImGui::EndPopup();
		}
	}

	// 並べ替え済みのパスを順に描き、閉じた枝の配下はまとめて飛ばす。
	void DrawFolders( FAssetBrowserState& State )
	{
		ImGui::PushStyleVar( ImGuiStyleVar_IndentSpacing, 14.0f );
		ImGui::PushStyleColor( ImGuiCol_Header, IM_COL32( 57, 87, 117, 255 ) );
		int32 Depth = 0; // 開いている親の数。
		for ( int32 Index = 0; Index < State.Folders.Num(); ++Index )
		{
			const FString& Folder = State.Folders[Index]; // ルートは空文字、それ以外は末尾が / の相対パス。
			int32 Level = IsEngineAsset( Folder ) ? -1 : 0; // Engine:/ に含まれる区切りを階層に数えない。
			for ( int32 I = 0; I < Folder.Len(); ++I )
			{
				Level += Folder[I] == '/';
			}
			while ( Depth > Level )
			{
				ImGui::TreePop();
				--Depth;
			}
			const bool bBranch = State.Folders.IsValidIndex( Index + 1 ) && IsInFolder( State.Folders[Index + 1], Folder ); // 次が子なら開閉できる。
			ImGuiTreeNodeFlags Flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick; // 名前のクリックと枝の展開を分ける。
			if ( !bBranch )
			{
				Flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
			}
			if ( Folder == State.Folder )
			{
				Flags |= ImGuiTreeNodeFlags_Selected;
			}
			if ( Folder.IsEmpty() )
			{
				Flags |= ImGuiTreeNodeFlags_DefaultOpen;
			}
			if ( State.bRevealFolder && IsInFolder( State.Folder, Folder ) )
			{
				ImGui::SetNextItemOpen( true );
			}
			const FString Path = Folder.Left( NMath::Max( 0, Folder.Len() - 1 ) ); // 除いた末尾の区切りより一つ前から名前を取る。
			const char* Name = *Path + ( Path.FindLast( "/" ) + 1 ); // 通常は末尾のフォルダー名を表示する。
			if ( Level == 0 )
			{
				Name = Folder.IsEmpty() ? NEditorCulture::Text( "コンテンツ", "Content" ) : EngineDisplayName;
			}
			const bool bOpen = ImGui::TreeNodeEx( Folder.IsEmpty() ? "##contentroot" : *Folder, Flags, "     %s", Name ); // 先頭にフォルダーの図柄を描く余白を確保。
			if ( ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen() )
			{
				Navigate( State, Folder );
			}
			if ( State.bRevealFolder && State.Folder == Folder )
			{
				ImGui::SetScrollHereY();
			}
			if ( ImGui::IsItemVisible() )
			{
				const ImVec2 Min = ImGui::GetItemRectMin(); // フォルダーの小さなタブと本体。
				const float X = Min.x + ImGui::GetTreeNodeToLabelSpacing(); // 開閉用の三角の右。
				const float Y = Min.y + ImGui::GetTextLineHeight() * 0.5f - 5; // 名前の上下中央。
				auto& Draw = *ImGui::GetWindowDrawList(); // 同じ行のクリップ範囲で描く。
				Draw.AddRectFilled( ImVec2( X, Y ), ImVec2( X + 6, Y + 3 ), IM_COL32( 186, 144, 75, 255 ), 1.0f );
				Draw.AddRectFilled( ImVec2( X, Y + 2 ), ImVec2( X + 14, Y + 11 ), IM_COL32( 211, 168, 101, 255 ), 1.0f );
			}
			const FString& Root = Folder.IsEmpty() ? State.ScannedRoot : State.ScannedEngineRoot; // 同名のフォルダーも実際の位置で見分ける。
			ImGui::SetItemTooltip( "%s", Level == 0 ? *Root : *Folder );
			DrawFolderMenu( State, Folder, false );
			if ( bBranch && bOpen )
			{
				++Depth;
			}
			else if ( bBranch )
			{
				while ( State.Folders.IsValidIndex( Index + 1 ) && IsInFolder( State.Folders[Index + 1], Folder ) )
				{
					++Index;
				}
			}
		}
		DrawFolderMenu( State, State.Folder, true );
		while ( Depth > 0 )
		{
			ImGui::TreePop();
			--Depth;
		}
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	// ルートは従来の種類別の名前、選択中のフォルダーではその直下に新規作成する。
	FString SuggestAssetPath( const FAssetBrowserState& State )
	{
		const FString Suggested = NAssetCreation::SuggestPath( State.ScannedRoot, State.NewKind ); // 拡張子は作成時に付く。
		if ( State.Folder.IsEmpty() || Suggested.IsEmpty() )
		{
			return Suggested;
		}
		const FString Base = State.Folder + Suggested.Mid( Suggested.FindLast( "/" ) + 1 ); // 選択中の場所で同名なら連番にする。
		for ( int32 Number = 1; Number <= 1000; ++Number )
		{
			const FString Path = Number == 1 ? Base : Base + "_" + FString::FromInt( Number ); // 最終確定時は作成側でも上書きを防ぐ。
			const FString FullPath = State.ScannedRoot / ( Path + NDebugUI::GetAssetExtension( State.NewKind ) ); // フォルダーとの衝突も避ける。
			if ( !NFileSystem::FileExists( FullPath ) && !NFileSystem::DirectoryExists( FullPath ) )
			{
				return Path;
			}
		}
		return FString();
	}

	// 表示幅に合わせて左の種別列と小画面用ポップアップで同じ項目を使う。
	void DrawCategories( FAssetBrowserState& State )
	{
		using NEditorCulture::Text;
		const char* Labels[] = { Text( "すべて", "All" ), Text( "編集可能", "Editable" ), Text( "スプライト", "Sprites" ), Text( "アニメーション", "Animations" ), Text( "ワールド", "Worlds" ), Text( "エフェクト", "Effects" ), "AI", Text( "テクスチャ", "Textures" ), Text( "モデル", "Models" ), Text( "サウンド", "Sounds" ), Text( "マテリアル", "Materials" ) }; // InCategory の分類番号に対応。
		constexpr EAssetBrowserKind Kinds[] = { EAssetBrowserKind::SpriteSheet, EAssetBrowserKind::ModelAnimation, EAssetBrowserKind::World, EAssetBrowserKind::Effect, EAssetBrowserKind::Blackboard, EAssetBrowserKind::Texture, EAssetBrowserKind::Model, EAssetBrowserKind::Sound, EAssetBrowserKind::Material }; // タイルと同じ識別色。
		static_assert( IM_COUNTOF( Labels ) == IM_COUNTOF( Kinds ) + 2 );
		for ( int32 Index = 0; Index < IM_COUNTOF( Labels ); ++Index )
		{
			ImGui::PushID( Index );
			ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( State.Category == Index ? ImGuiCol_Header : ImGuiCol_Button ) );
			ImGui::PushStyleVar( ImGuiStyleVar_ButtonTextAlign, ImVec2( 0.0f, 0.5f ) );
			if ( ImGui::Button( Labels[Index], ImVec2( -FLT_MIN, ImGui::GetTextLineHeight() + 2 ) ) )
			{
				State.Category = State.Category == Index ? 0 : Index;
			}
			ImGui::PopStyleVar();
			ImGui::PopStyleColor();
			if ( Index >= 2 )
			{
				const ImVec2 Min = ImGui::GetItemRectMin(); // 各分類ボタンの左端。
				ImGui::GetWindowDrawList()->AddRectFilled( Min, ImVec2( Min.x + 2, ImGui::GetItemRectMax().y ), ImGui::GetColorU32( KindColor( Kinds[Index - 2] ) ) );
			}
			ImGui::PopID();
		}
	}

	// 現在地の各階層から親へ戻れるようにし、収まらないときは各階層を一覧から選べるようにする。
	void DrawBreadcrumbs( FAssetBrowserState& State, float Width )
	{
		using NEditorCulture::Text;
		const FString Current = State.Folder; // 移動してもクリックしたフレーム中の区切り位置を保つ。
		const bool bEngine = IsEngineAsset( Current ); // 同梱素材の起点はプロジェクトから独立したボタンにする。
		const char* Root = bEngine ? EngineDisplayName : Text( "コンテンツ", "Content" ); // ツリーと同じ表示名。
		const int32 Offset = bEngine ? static_cast<int32>( sizeof( EnginePrefix ) - 1 ) : 0; // 起点より下の最初の文字。
		const auto& Style = ImGui::GetStyle(); // 階層ごとのボタンの余白と区切りの幅を数える。
		float Required = ImGui::CalcTextSize( Root ).x + ImGui::CalcTextSize( *Current + Offset ).x + Style.FramePadding.x * 2; // パンくずの表示に必要な幅。
		for ( int32 I = Offset; I < Current.Len(); ++I )
		{
			if ( Current[I] == '/' )
			{
				Required += 2 * ( Style.FramePadding.x + Style.ItemSpacing.x ) + ImGui::CalcTextSize( ">" ).x;
			}
		}
		if ( Width < Required || ImGui::GetWindowWidth() < 560 )
		{
			const FString Caption = Current.Len() == Offset ? FString( Root ) : FString( Root ) / Current.Mid( Offset ); // 狭い画面でも参照元を表示する。
			if ( ImGui::Button( *Caption, ImVec2( NMath::Max( 30.0f, Width ), 0 ) ) )
			{
				ImGui::OpenPopup( "##folderpicker" );
			}
			ImGui::SetNextWindowSizeConstraints( ImVec2( 185, 0 ), ImVec2( 380, 290 ) );
			if ( ImGui::BeginPopup( "##folderpicker" ) )
			{
				DrawFolders( State );
				if ( Current != State.Folder )
				{
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndPopup();
			}
			return;
		}
		ImGui::PushStyleColor( ImGuiCol_Button, IM_COL32( 0, 0, 0, 0 ) );
		if ( ImGui::Button( Root ) )
		{
			Navigate( State, Current.Left( Offset ) );
		}
		int32 Start = Offset; // 表示する階層名の先頭。
		while ( Start < Current.Len() )
		{
			const int32 End = Current.Find( "/", ESearchCase::CaseSensitive, Start ); // 階層の終端。
			if ( End == INDEX_NONE )
			{
				break;
			}
			ImGui::SameLine();
			ImGui::TextDisabled( ">" );
			ImGui::SameLine();
			ImGui::PushID( Start );
			if ( ImGui::Button( *Current.Mid( Start, End - Start ) ) )
			{
				Navigate( State, Current.Left( End + 1 ) );
			}
			ImGui::PopID();
			Start = End + 1;
		}
		ImGui::PopStyleColor();
	}

	FString PendingOpenRequest;

	// 通常は三秒ごとに更新する。編集で内容が変わった直後は待たずに反映する。
	void Rescan( FAssetBrowserState& State, bool bForce )
	{
		CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
		if ( Assets == nullptr )
		{
			return;
		}
		const FString Root = Assets->GetRootDirectory();
		const double Now = ImGui::GetTime();
		if ( !bForce && Root == State.ScannedRoot && Now - State.LastScanTime < 3.0 )
		{
			return;
		}
		State.LastScanTime = Now;
		NDebugUI::ScanAssetBrowser( State, Root, State.bShowEngineContent ? Assets->GetEngineContentDirectory() : FString() );
	}

	// 一覧を描き終えてから名前を確定する。失敗したときは入力を残して修正できるようにする。
	void DrawNewFolderDialog( FAssetBrowserState& State )
	{
		using NEditorCulture::Text;
		const char* Title = Text( "新規フォルダー###CreateFolder", "New Folder###CreateFolder" ); // 表示言語に依存しない識別子。
		if ( State.bRequestNewFolder )
		{
			State.bRequestNewFolder = false;
			ImGui::OpenPopup( Title );
		}
		if ( !ImGui::BeginPopupModal( Title, nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			return;
		}
		ImGui::TextDisabled( "%s / %s", Text( "コンテンツ", "Content" ), *State.NewFolderParent );
		if ( ImGui::IsWindowAppearing() )
		{
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::SetNextItemWidth( 290.0f );
		if ( NDebugUI::InputStringWithHint( "##foldername", Text( "名前", "Name" ), State.NewFolderName, ImGuiInputTextFlags_AutoSelectAll ) )
		{
			State.NewFolderError.Empty();
		}
		const bool bEnter = ( ImGui::IsItemFocused() || ImGui::IsItemDeactivated() ) && ImGui::IsKeyPressed( ImGuiKey_Enter, false ); // 入力欄で確定したときだけ作成する。
		if ( !State.NewFolderError.IsEmpty() )
		{
			ImGui::TextColored( ImVec4( 1, 0.55f, 0.43f, 1 ), "%s", *State.NewFolderError );
		}
		const bool bCancel = ImGui::Button( Text( "キャンセル", "Cancel" ), ImVec2( 94, 0 ) ) || ImGui::IsKeyPressed( ImGuiKey_Escape, false ); // 確定前はディスクを変更しない。
		ImGui::SameLine();
		ImGui::BeginDisabled( State.NewFolderName.IsEmpty() );
		const bool bCreate = ImGui::Button( Text( "作成", "Create" ), ImVec2( 94, 0 ) ); // 同名や無効な名前は保存直前にも検証する。
		ImGui::EndDisabled();
		FString Created; // 作成した階層の相対パス。
		if ( bCancel )
		{
			ImGui::CloseCurrentPopup();
		}
		else if ( ( bCreate || bEnter ) && !State.NewFolderName.IsEmpty() && NAssetCreation::CreateFolder( State.ScannedRoot, State.NewFolderParent, State.NewFolderName, Created, State.NewFolderError ) )
		{
			State.Filter.Empty();
			State.Category = 0;
			State.SelectedPath.Empty();
			State.StatusMessage.Empty();
			State.bStatusIsError = false;
			State.bRevealCreated = false;
			Navigate( State, Created );
			Rescan( State, true );
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	// 新規作成の種類と保存先を選ぶ。編集中の文書を閉じられない場合も作成済みの項目を選択しておく。
	void DrawNewAsset( FAssetBrowserState& State, const TCallable<bool( const FString& )>& OnOpen )
	{
		using NEditorCulture::Text;
		const char* Title = Text( "新規アセット###CreateAsset", "New asset###CreateAsset" ); // 言語が変わっても同じ画面を使う。
		ImGui::BeginDisabled( IsEngineAsset( State.Folder ) );
		const bool bNew = ImGui::Button( Text( "    追加", "    Add" ) ); // プロジェクト内の作成操作。
		ImGui::EndDisabled();
		const ImVec2 MinButton = ImGui::GetItemRectMin(); // 追加操作は緑の十字で示す。
		const ImVec2 Plus( MinButton.x + 11, MinButton.y + ImGui::GetFrameHeight() * 0.5f ); // ボタン左の余白の中央。
		auto& Icons = *ImGui::GetWindowDrawList(); // ボタン上の印を描く。
		Icons.AddLine( ImVec2( Plus.x - 5, Plus.y ), ImVec2( Plus.x + 5, Plus.y ), IM_COL32( 147, 211, 69, 255 ), 2.0f );
		Icons.AddLine( ImVec2( Plus.x, Plus.y - 5 ), ImVec2( Plus.x, Plus.y + 5 ), IM_COL32( 147, 211, 69, 255 ), 2.0f );
		if ( bNew )
		{
			State.NewPath = SuggestAssetPath( State );
			State.NewError.Empty();
			ImGui::OpenPopup( Title );
		}
		bool bOpen = true; // 閉じるボタンで保存せずに戻る。
		if ( !ImGui::BeginPopupModal( Title, &bOpen, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			return;
		}
		constexpr EAssetBrowserKind Kinds[] = { EAssetBrowserKind::World, EAssetBrowserKind::Material, EAssetBrowserKind::Effect, EAssetBrowserKind::SpriteSheet, EAssetBrowserKind::ModelAnimation, EAssetBrowserKind::Blackboard, EAssetBrowserKind::StateMachine, EAssetBrowserKind::BehaviorTree };
		const float CellWidth = NMath::Max( 146.0f, ImGui::GetFontSize() * 9.5f ); // 長い種類名も収める。
		const int32 Columns = NMath::Clamp( static_cast<int32>( ( ImGui::GetWindowViewport()->WorkSize.x - 40 ) / ( CellWidth + ImGui::GetStyle().ItemSpacing.x ) ), 1, 4 ); // 狭い画面では折り返す。
		int32 Cell = 0; // 各行の先頭で改行する。
		for ( const EAssetBrowserKind Kind : Kinds )
		{
			if ( Cell++ % Columns != 0 )
			{
				ImGui::SameLine();
			}
			const char* Label = NDebugUI::ToString( Kind ); // 文字列は表示だけに使う。
			const bool bSelected = State.NewKind == Kind; // 選択した種類の色で枠を表示する。
			ImGui::PushID( static_cast<int>( Kind ) );
			ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( bSelected ? ImGuiCol_Header : ImGuiCol_FrameBg ) );
			const float Height = 60 + ImGui::GetFontSize(); // アイコンと一行の表示名。
			const bool bChoose = ImGui::Button( "##type", ImVec2( CellWidth, Height ) );
			ImGui::PopStyleColor();
			ImGui::PopID();
			const ImVec2 Min = ImGui::GetItemRectMin(); // アイコンとラベルの描画位置。
			const float Center = Min.x + CellWidth * 0.5f; // 列の中央。
			auto& Draw = *ImGui::GetWindowDrawList(); // 一覧と同じ図柄を使う。
			DrawAssetIcon( Draw, Kind, ImVec2( Center, Min.y + 27 ) );
			Draw.AddText( ImVec2( Center - ImGui::CalcTextSize( Label ).x * 0.5f, Min.y + 52 ), ImGui::GetColorU32( ImGuiCol_Text ), Label );
			if ( bSelected )
			{
				Draw.AddRect( Min, ImGui::GetItemRectMax(), ImGui::GetColorU32( KindColor( Kind ) ), 3.0f, 0, 2.0f );
			}
			if ( bChoose && !bSelected )
			{
				State.NewKind = Kind;
				State.NewPath = SuggestAssetPath( State );
				State.NewError.Empty();
			}
		}
		ImGui::Spacing();
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled( "Assets /" );
		ImGui::SameLine();
		if ( ImGui::IsWindowAppearing() )
		{
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::SetNextItemWidth( NMath::Max( CellWidth * Columns - 162, 55.0f ) );
		if ( NDebugUI::InputStringWithHint( "##path", Text( "名前", "Name" ), State.NewPath, ImGuiInputTextFlags_AutoSelectAll ) )
		{
			State.NewError.Empty();
		}
		const bool bEnter = ImGui::IsItemActive() && ImGui::IsKeyPressed( ImGuiKey_Enter, false ); // 名前を確定して作成する。
		ImGui::SameLine();
		ImGui::TextDisabled( "%s", NDebugUI::GetAssetExtension( State.NewKind ) );
		if ( !State.NewError.IsEmpty() )
		{
			ImGui::TextColored( ImVec4( 1, 0.55f, 0.43f, 1 ), "%s", *State.NewError );
		}
		ImGui::Separator();
		ImGui::Checkbox( Text( "作成後に開く", "Open after creation" ), &State.bOpenCreated );
		if ( Columns >= 3 )
		{
			ImGui::SameLine( CellWidth * Columns - 183 );
		}
		if ( ImGui::Button( Text( "キャンセル", "Cancel" ), ImVec2( 94, 0 ) ) || ImGui::IsKeyPressed( ImGuiKey_Escape, false ) )
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		ImGui::BeginDisabled( State.NewPath.IsEmpty() );
		ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( ImGuiCol_ButtonActive ) );
		const bool bCreate = ImGui::Button( Text( "作成", "Create" ), ImVec2( 94, 0 ) ); // 空欄では確定しない。
		ImGui::PopStyleColor();
		ImGui::EndDisabled();
		FString Created; // 成功時だけ一覧と編集画面を更新する。
		if ( ( bCreate || bEnter ) && !State.NewPath.IsEmpty() && NAssetCreation::Create( State.ScannedRoot, State.NewKind, State.NewPath, Created, State.NewError ) )
		{
			State.Filter.Empty();
			State.Category = 0;
			Navigate( State, AssetFolder( Created ) );
			State.SelectedPath = Created;
			State.bRevealCreated = true;
			Rescan( State, true );
			State.bStatusIsError = State.bOpenCreated && ( !OnOpen || !OnOpen( Created ) );
			State.StatusMessage = State.bStatusIsError ? FString( Text( "作成済み・開けません  ", "Created but not opened  " ) ) + Created : FString();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	// 改名・削除の確認ウィンドウ。参照しているアセットの一覧を見せて、改名なら、参照も書き換える
	void DrawManageDialog( FAssetBrowserState& State, CAssetSubsystem& Assets )
	{
		using EDialog = FAssetBrowserState::EDialog;
		if ( State.Dialog == EDialog::None || IsEngineAsset( State.DialogPath ) )
		{
			return;
		}
		const char* Title = State.Dialog == EDialog::Rename ? NEditorCulture::Text( "名前の変更###AssetManageDialog", "Rename asset###AssetManageDialog" ) : NEditorCulture::Text( "削除###AssetManageDialog", "Delete asset###AssetManageDialog" );
		if ( State.bOpenDialogRequested )
		{
			State.bOpenDialogRequested = false;
			ImGui::OpenPopup( Title );
		}
		bool bOpen = true;
		ImGui::SetNextWindowSize( ImVec2( 520.0f, 0.0f ), ImGuiCond_Appearing );
		if ( !ImGui::BeginPopupModal( Title, &bOpen, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			if ( !bOpen )
			{
				State.Dialog = EDialog::None;
			}
			return;
		}
		ImGui::TextUnformatted( UI_TEXT( State.DialogPath ) );
		int32 NumReferences = 0;
		for ( const FAssetReference& Reference : State.DialogReferences )
		{
			NumReferences += Reference.Count;
		}
		if ( State.DialogReferences.Num() > 0 )
		{
			if ( State.Dialog == EDialog::Rename )
			{
				ImGui::TextDisabled( NEditorCulture::Text( "参照 %d 件を更新（%d ファイル）", "Update %d references in %d files" ), NumReferences, State.DialogReferences.Num() );
			}
			else
			{
				ImGui::TextColored( ImVec4( 1.0f, 0.75f, 0.35f, 1.0f ), NEditorCulture::Text( "参照 %d 件が切れます（%d ファイル）", "Breaks %d references in %d files" ), NumReferences, State.DialogReferences.Num() );
			}
			ImGui::BeginChild( "##refs", ImVec2( 0.0f, NMath::Min( 160.0f, 22.0f * static_cast<float>( State.DialogReferences.Num() ) + 8.0f ) ), ImGuiChildFlags_Borders );
			for ( const FAssetReference& Reference : State.DialogReferences )
			{
				ImGui::BulletText( "%s  (%d)", UI_TEXT( Reference.FilePath ), Reference.Count );
			}
			ImGui::EndChild();
		}
		else
		{
			ImGui::TextDisabled( NEditorCulture::Text( "参照なし", "Nothing refers to this file." ) );
		}
		bool bDone = false;
		if ( State.Dialog == EDialog::Rename )
		{
			ImGui::SetNextItemWidth( -FLT_MIN );
			NDebugUI::InputStringWithHint( "##newpath", NEditorCulture::Text( "新しいパス", "new path (same extension)" ), State.RenameNewPath );
			ImGui::BeginDisabled( State.RenameNewPath.IsEmpty() || State.RenameNewPath == State.DialogPath );
			if ( ImGui::Button( NEditorCulture::Text( "変更", "Rename" ) ) )
			{
				const FAssetRenameResult Result = NAssetReferences::RenameAsset( Assets, State.DialogPath, State.RenameNewPath );
				if ( Result.bSuccess )
				{
					State.StatusMessage = FString( NEditorCulture::Text( "更新した参照  ", "Updated references  " ) ) + FString::FromInt( Result.Updated.Num() );
					State.bStatusIsError = false;
					Navigate( State, AssetFolder( State.RenameNewPath ) );
					State.SelectedPath = State.RenameNewPath;
					State.LastScanTime = -100.0;
				}
				else
				{
					State.StatusMessage = NEditorCulture::Text( "変更失敗 ｜", "Rename failed: " ) + Result.Error;
					State.bStatusIsError = true;
				}
				bDone = true;
			}
			ImGui::EndDisabled();
		}
		else
		{
			if ( ImGui::Button( NEditorCulture::Text( "削除", "Delete" ) ) )
			{
				FString Error;
				if ( NAssetReferences::DeleteAsset( Assets, State.DialogPath, &Error ) )
				{
					State.StatusMessage.Empty();
					State.bStatusIsError = false;
					State.SelectedPath = FString();
					State.LastScanTime = -100.0;
				}
				else
				{
					State.StatusMessage = NEditorCulture::Text( "削除失敗 ｜", "Delete failed: " ) + Error;
					State.bStatusIsError = true;
				}
				bDone = true;
			}
		}
		ImGui::SameLine();
		if ( ImGui::Button( NEditorCulture::Text( "キャンセル", "Cancel" ) ) )
		{
			bDone = true;
		}
		if ( bDone )
		{
			State.Dialog = EDialog::None;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	void Open( FAssetBrowserState& State, const TCallable<bool( const FString& )>& OnOpen, const FString& Path )
	{
		State.SelectedPath = Path;
		if ( !OnOpen || !OnOpen( Path ) )
		{
			State.StatusMessage = FString( NEditorCulture::Text( "開けません  ", "Cannot open  " ) ) + Path;
			State.bStatusIsError = true;
		}
		else
		{
			State.StatusMessage.Empty();
			State.bStatusIsError = false;
		}
	}
}

void NDebugUI::ScanAssetBrowser( FAssetBrowserState& State, const FString& Root, const FString& EngineRoot )
{
	if ( Root != State.ScannedRoot )
	{
		State.Folder.Empty();
		State.Back.Reset();
		State.Forward.Reset();
		State.SelectedPath.Empty();
		State.NewFolderParent.Empty();
		State.NewFolderName.Empty();
		State.bRequestNewFolder = false;
	}
	State.ScannedRoot = Root;
	State.ScannedEngineRoot = EngineRoot;
	State.Entries.Reset();
	State.VisibleCategory = -1;
	State.VisibleEntries.Reset();
	State.Folders.Reset();
	const auto& Files = NFileSystem::GetPlatformFileSystem(); // フォルダーと対応ファイルを同じ走査で集める。
	// 実際の場所と、ブラウザやワールドが持つパスを分け、指定された起点より下だけを調べる。
	const auto Scan = [&]( const FString& Base, const FString& Prefix )
	{
		const int32 First = State.Folders.Num(); // ほかの起点で登録したフォルダーは再走査しない。
		State.Folders.Add( Prefix );
		if ( Base.IsEmpty() || !Files.DirectoryExists( Base ) )
		{
			return;
		}
		for ( int32 Index = First; Index < State.Folders.Num(); ++Index )
		{
			const FString Folder = State.Folders[Index]; // 子の追加時に配列が移動しても使えるようコピーする。
			const FString Relative = Folder.Mid( Prefix.Len() ); // Engine:/ を OS のパスに含めない。
			const FString Directory = Relative.IsEmpty() ? Base : Base / Relative.Left( Relative.Len() - 1 ); // 末尾の区切りを除いた列挙先。
			const auto Visit = [&]( const FString& Name, bool bDirectory ) // リンクによる循環や Assets 外への移動を避ける。
			{
				if ( Name == "." || Name == ".." )
				{
					return;
				}
				const FString Path = Folder + Name; // ブラウザと配置処理は共通の相対パスを使う。
				if ( bDirectory )
				{
					if ( Files.IsDirectDirectory( Directory / Name ) )
					{
						State.Folders.Add( Path + "/" );
					}
					return;
				}
				FAssetBrowserEntry Entry; // 専用エディターのない画像やモデルも対象に含める。
				if ( NDebugUI::TryGetAssetBrowserKind( Path, Entry.Kind ) )
				{
					Entry.Path = Path;
					Entry.Size = Files.GetFileSize( Directory / Name );
					State.Entries.Add( Entry );
				}
			};
			Files.VisitDirectory( Directory, "*", Visit );
		}
	};
	Scan( Root, FString() );
	if ( State.bShowEngineContent && !EngineRoot.IsEmpty() && Files.DirectoryExists( EngineRoot ) )
	{
		Scan( EngineRoot, EnginePrefix );
	}
	else if ( IsEngineAsset( State.SelectedPath ) )
	{
		State.SelectedPath.Empty();
	}
	// 起動時に展開されるプロジェクトの先頭に、閉じた同梱素材のルートを並べる。
	State.Folders.Sort( []( const FString& A, const FString& B )
	{
		const bool bEngine = IsEngineAsset( A ); // プロジェクトに EngineContent という名前のフォルダーがあっても混ぜない。
		return bEngine != IsEngineAsset( B ) ? bEngine : A < B;
	} );
	State.Entries.Sort( []( const FAssetBrowserEntry& A, const FAssetBrowserEntry& B )
	{
		const bool bEngine = IsEngineAsset( A.Path ); // プロジェクトの素材を同梱品より前に並べる。
		return bEngine != IsEngineAsset( B.Path ) ? !bEngine : A.Path < B.Path;
	} );
	if ( !State.Folder.IsEmpty() && State.Folders.Find( State.Folder ) == INDEX_NONE )
	{
		State.Folder.Empty();
		State.bRevealFolder = true;
	}
}

bool NDebugUI::RevealAsset( FAssetBrowserState& State, const FString& AssetPath )
{
	if ( IsEngineAsset( AssetPath ) )
	{
		State.bShowEngineContent = true;
	}
	Rescan( State, true );
	for ( const auto& Entry : State.Entries )
	{
		if ( Entry.Path.Equals( AssetPath, ESearchCase::IgnoreCase ) )
		{
			State.Filter.Empty();
			State.Category = 0;
			Navigate( State, AssetFolder( Entry.Path ) );
			State.SelectedPath = Entry.Path;
			State.bRevealCreated = true;
			State.StatusMessage.Empty();
			State.bStatusIsError = false;
			return true;
		}
	}
	return false;
}

const char* NDebugUI::GetAssetExtension( EAssetBrowserKind Kind )
{
	for ( const FKindInfo& Info : KindTable )
	{
		if ( Info.Kind == Kind )
		{
			return Info.Extension;
		}
	}
	return "";
}

bool NDebugUI::TryGetAssetBrowserKind( const FString& Path, EAssetBrowserKind& OutKind )
{
	for ( const FKindInfo& Info : KindTable )
	{
		if ( Path.EndsWith( Info.Extension, ESearchCase::IgnoreCase ) )
		{
			OutKind = Info.Kind;
			return true;
		}
	}
	// 詳細欄のモデル選択と同じ対象に絞り、モーション専用の形式を除く。
	if ( NWorldProperty::GetAssetExtensions( "Model" ).ContainsByPredicate( [&]( const FString& Extension ) { return Path.EndsWith( Extension, ESearchCase::IgnoreCase ); } ) )
	{
		OutKind = EAssetBrowserKind::Model;
		return true;
	}
	// バックエンドが読める音の形式（mp3 / ogg のほか、wma / aac / m4a / flac など。環境による）
	if ( const CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>() )
	{
		for ( const FString& Extension : Assets->GetReadableSoundExtensions() )
		{
			if ( Path.EndsWith( Extension, ESearchCase::IgnoreCase ) )
			{
				OutKind = EAssetBrowserKind::Sound;
				return true;
			}
		}
	}
	return false;
}

void NDebugUI::RequestOpenAssetInEditor( const FString& AssetPath )
{
	PendingOpenRequest = AssetPath;
}

bool NDebugUI::TakeOpenAssetRequest( FString& OutPath )
{
	if ( PendingOpenRequest.IsEmpty() )
	{
		return false;
	}
	OutPath = PendingOpenRequest;
	PendingOpenRequest = FString();
	return true;
}

bool NDebugUI::HasEditor( EAssetBrowserKind Kind )
{
	return Kind == EAssetBrowserKind::SpriteSheet || Kind == EAssetBrowserKind::ModelAnimation || Kind == EAssetBrowserKind::World || Kind == EAssetBrowserKind::Effect || Kind == EAssetBrowserKind::Material || Kind == EAssetBrowserKind::Sound
		|| Kind == EAssetBrowserKind::Blackboard || Kind == EAssetBrowserKind::StateMachine || Kind == EAssetBrowserKind::BehaviorTree;
}

const char* NDebugUI::ToString( EAssetBrowserKind Kind )
{
	switch ( Kind )
	{
	case EAssetBrowserKind::SpriteSheet:
		return NEditorCulture::Text( "スプライト", "Sprite sheet" );
	case EAssetBrowserKind::ModelAnimation:
		return NEditorCulture::Text( "モデルアニメ", "Model animation" );
	case EAssetBrowserKind::World:
		return NEditorCulture::Text( "ワールド", "World" );
	case EAssetBrowserKind::Effect:
		return NEditorCulture::Text( "エフェクト", "Effect" );
	case EAssetBrowserKind::Material:
		return NEditorCulture::Text( "マテリアル", "Material" );
	case EAssetBrowserKind::MaterialInstance:
		return NEditorCulture::Text( "インスタンス", "Material Instance" );
	case EAssetBrowserKind::Blackboard:
		return NEditorCulture::Text( "ブラックボード", "Blackboard" );
	case EAssetBrowserKind::StateMachine:
		return NEditorCulture::Text( "ステートマシン", "State machine" );
	case EAssetBrowserKind::BehaviorTree:
		return NEditorCulture::Text( "ビヘイビアツリー", "Behavior tree" );
	case EAssetBrowserKind::PartsCatalog:
		return NEditorCulture::Text( "AI パーツ", "AI parts catalog" );
	case EAssetBrowserKind::Texture:
		return NEditorCulture::Text( "テクスチャ", "Texture" );
	case EAssetBrowserKind::Model:
		return NEditorCulture::Text( "モデル", "Model" );
	default:
		return NEditorCulture::Text( "サウンド", "Sound" );
	}
}

void NDebugUI::DrawAssetBrowser( FAssetBrowserState& State, const TCallable<bool( const FString& )>& OnOpen, const TCallable<bool( const FString& )>& IsOpenInEditor, bool* pOpen )
{
	const ImGuiViewport* MainViewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos( ImVec2( MainViewport->Pos.x + 20.0f, MainViewport->Pos.y + 44.0f ), ImGuiCond_FirstUseEver );
	ImGui::SetNextWindowSize( ImVec2( NMath::Min( 560.0f, MainViewport->Size.x - 40.0f ), NMath::Min( 640.0f, MainViewport->Size.y - 60.0f ) ), ImGuiCond_FirstUseEver );
	State.bActiveView = false;
	if ( State.bFocusWindow )
	{
		ImGui::SetNextWindowCollapsed( false );
		ImGui::SetNextWindowFocus();
		State.bFocusWindow = false;
	}
	if ( ImGui::Begin( NEditorCulture::Text( "コンテンツブラウザ###Project", "Content Browser###Project" ), pOpen ) )
	{
		DrawAssetBrowserContents( State, OnOpen, IsOpenInEditor );
	}
	ImGui::End();
}

void NDebugUI::DrawAssetBrowserContents( FAssetBrowserState& State, const TCallable<bool( const FString& )>& OnOpen, const TCallable<bool( const FString& )>& IsOpenInEditor )
{
	State.bActiveView = ImGui::IsWindowFocused( ImGuiFocusedFlags_ChildWindows );
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>(); // エディターとゲームの共通アセット管理。
	if ( Assets == nullptr )
	{
		ImGui::TextUnformatted( NEditorCulture::Text( "アセットを取得できません", "Assets unavailable" ) );
		return;
	}
	Rescan( State, false );

	// パネル内の検索やダイアログ、ほかのウィンドウのキー操作を奪わない。
	const bool bAllowShortcuts = ImGui::IsWindowFocused( ImGuiFocusedFlags_ChildWindows ) && !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopup ) && !ImGui::GetDragDropPayload(); // ブラウザ本体と子の一覧だけが対象。
	if ( bAllowShortcuts && !State.Folder.IsEmpty() && ImGui::Shortcut( ImGuiMod_Ctrl | ImGuiKey_Backspace ) )
	{
		Navigate( State, AssetFolder( State.Folder.Left( State.Folder.Len() - 1 ) ) );
	}
	if ( bAllowShortcuts && ImGui::Shortcut( ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_N ) )
	{
		RequestNewFolder( State, State.Folder );
	}
	const bool bOpenSelection = bAllowShortcuts && ImGui::Shortcut( ImGuiMod_Ctrl | ImGuiKey_E ); // 選択が絞り込み結果に残っている場合だけ開く。
	const bool bEnter = bAllowShortcuts && ImGui::IsKeyChordPressed( ImGuiKey_Enter ); // 絞り込みや履歴のボタンでは通常の決定操作を使う。

	bool bGrid = State.ViewMode < 0 ? ImGui::GetWindowDockID() != 0 : State.ViewMode == 1; // 窓の移動や再表示で表示形式を変えない。
	using NEditorCulture::Text;
	const float Width = ImGui::GetContentRegionAvail().x; // ドッキングの幅に応じて左の二列をメニューに畳む。
	const float Gap = ImGui::GetStyle().ItemSpacing.x; // 操作の間隔。
	const float GridWidth = ImGui::CalcTextSize( Text( "タイル", "Grid" ) ).x + 34; // 切替ボタンの幅。
	const float TableWidth = ImGui::CalcTextSize( Text( "表", "Table" ) ).x + 34; // アイコンと表記を含む。
	const char* Settings = Text( "設定", "Settings" ); // 表示するコンテンツをこの一覧だけで切り替える。
	const float SettingsWidth = ImGui::CalcTextSize( Settings ).x + ImGui::GetStyle().FramePadding.x * 2; // 言語に応じた設定ボタンの幅。
	const float SwitchWidth = GridWidth + TableWidth + 2 + Gap + SettingsWidth; // 画面右の表示切替。
	const bool bTree = Width >= 530.0f; // 狭い場合は現在地のボタンから選ぶ。
	const bool bKinds = Width >= 760.0f; // 狭い場合は検索の左のボタンから選ぶ。
	DrawNewAsset( State, OnOpen );
	ImGui::SameLine();
	if ( ImGui::Button( Text( "更新", "Refresh" ) ) )
	{
		Rescan( State, true );
	}
	ImGui::SetItemTooltip( "%s", UI_TEXT( State.ScannedRoot ) );
	ImGui::SameLine();
	DrawHistoryButton( State, true );
	ImGui::SameLine( 0, 1 );
	DrawHistoryButton( State, false );
	if ( Width >= 415 )
	{
		ImGui::SameLine();
	}
	const float Remaining = ImGui::GetContentRegionAvail().x; // 先頭の追加・履歴操作より右の空き。
	DrawBreadcrumbs( State, Remaining - Gap - SwitchWidth );
	if ( Remaining > SwitchWidth + 32.0f )
	{
		ImGui::SameLine();
	}
	ImGui::SetCursorPosX( ImGui::GetCursorPosX() + NMath::Max( 0.0f, ImGui::GetContentRegionAvail().x - SwitchWidth ) );
	if ( DrawViewButton( Text( "タイル", "Grid" ), true, bGrid, GridWidth ) )
	{
		bGrid = true;
	}
	ImGui::SameLine( 0.0f, 2.0f );
	if ( DrawViewButton( Text( "表", "Table" ), false, !bGrid, TableWidth ) )
	{
		bGrid = false;
	}
	State.ViewMode = bGrid ? 1 : 0;
	ImGui::SameLine();
	if ( ImGui::Button( Settings ) )
	{
		ImGui::OpenPopup( "##browsersettings" );
	}
	if ( ImGui::BeginPopup( "##browsersettings" ) )
	{
		if ( ImGui::MenuItem( Text( "EngineContent を表示", "Show Engine Content" ), nullptr, &State.bShowEngineContent ) )
		{
			Rescan( State, true );
		}
		ImGui::EndPopup();
	}
	ImGui::Separator();

	const float Height = NMath::Max( 90.0f, ImGui::GetContentRegionAvail().y ); // 一覧と両脇の枠を同じ高さにする。
	ImGui::PushStyleColor( ImGuiCol_ChildBg, IM_COL32( 28, 29, 31, 255 ) );
	if ( bTree )
	{
		const float TreeWidth = NMath::Clamp( Width * 0.17f, 145.0f, 285.0f ); // 参照元のツリーに約六分の一を割く。
		if ( ImGui::BeginChild( "##folders", ImVec2( TreeWidth, Height ), ImGuiChildFlags_AlwaysUseWindowPadding ) )
		{
			DrawFolders( State );
		}
		ImGui::EndChild();
		ImGui::SameLine();
	}
	if ( bKinds )
	{
		const float KindWidth = NMath::Max( 128.0f, ImGui::GetFontSize() * 8.0f + 20 ); // 日本語の分類名とスクロールバーを確保。
		if ( ImGui::BeginChild( "##kinds", ImVec2( KindWidth, Height ), ImGuiChildFlags_AlwaysUseWindowPadding ) )
		{
			ImGui::TextUnformatted( Text( "フィルタ", "Filters" ) );
			DrawCategories( State );
		}
		ImGui::EndChild();
		ImGui::SameLine();
	}
	ImGui::PopStyleColor();
	ImGui::BeginGroup();
	if ( !bKinds )
	{
		if ( ImGui::Button( Text( "フィルタ", "Filters" ) ) )
		{
			ImGui::OpenPopup( "##kindpicker" );
		}
		ImGui::SetNextWindowSizeConstraints( ImVec2( 158, 0 ), ImVec2( 260, 320 ) );
		if ( ImGui::BeginPopup( "##kindpicker" ) )
		{
			DrawCategories( State );
			ImGui::EndPopup();
		}
		ImGui::SameLine();
	}
	ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding, ImGui::GetFrameHeight() * 0.5f );
	ImGui::SetNextItemWidth( NMath::Min( 430.0f, ImGui::GetContentRegionAvail().x ) );
	if ( State.bFocusSearch )
	{
		ImGui::SetKeyboardFocusHere();
		State.bFocusSearch = false;
	}
	NDebugUI::InputStringWithHint( "##browserfilter", Text( "  コンテンツを検索", "  Search content" ), State.Filter );
	ImGui::PopStyleVar();

	// タイルと表で同じ一覧を使う。スクロールやドロワーのアニメーションのたびに全件を検索しない。
	auto& Visible = State.VisibleEntries; // 再走査で添字が変わる場合は ScanAssetBrowser が無効にする。
	if ( State.VisibleCategory != State.Category || State.VisibleFilter != State.Filter || State.VisibleFolder != State.Folder )
	{
		State.VisibleCategory = State.Category;
		State.VisibleFilter = State.Filter;
		State.VisibleFolder = State.Folder;
		Visible.Reset();
		Visible.Reserve( State.Entries.Num() );
		const FString Filter = State.Filter.Replace( "\\", "/" ); // エクスプローラーから貼り付けた区切りも扱う。
		const bool bSearchAll = State.Folder.IsEmpty() && !Filter.IsEmpty(); // プロジェクトのルートで検索したときは同梱素材も対象にする。
		const FString EngineFilter = Filter.Equals( EngineDisplayName, ESearchCase::IgnoreCase ) ? FString( EnginePrefix ) : Filter.Replace( "EngineContent/", EnginePrefix, ESearchCase::IgnoreCase ); // 表示名でも Engine:/ でも同梱素材を検索できる。
		for ( int32 Index = 0; Index < State.Entries.Num(); ++Index )
		{
			const FAssetBrowserEntry& Entry = State.Entries[Index]; // フォルダー、種類、名前の順に絞る。
			if ( ( !bSearchAll && !IsInFolder( Entry.Path, State.Folder ) ) || !InCategory( State.Category, Entry ) )
			{
				continue;
			}
			const FString& Query = IsEngineAsset( Entry.Path ) ? EngineFilter : Filter; // プロジェクト内の同名フォルダーは元の入力で照合する。
			if ( Query.IsEmpty() || Entry.Path.Contains( Query, ESearchCase::IgnoreCase ) )
			{
				Visible.Add( Index );
			}
		}
	}
	const int32 NumShown = Visible.Num(); // 検索で表示する件数。
	if ( bOpenSelection )
	{
		for ( const int32 Index : Visible )
		{
			const FAssetBrowserEntry& Entry = State.Entries[Index]; // 画面外までスクロールした選択も一覧に含まれていれば有効。
			if ( Entry.Path == State.SelectedPath && CanEditAsset( Entry ) )
			{
				Open( State, OnOpen, Entry.Path );
				break;
			}
		}
	}

	// 選択、ドラッグ、ダブルクリック、右クリック後の確認操作は表とタイルで共有する。
	const auto HandleEntry = [&]( const FAssetBrowserEntry& Entry, bool bPressed )
	{
		const bool bEditable = CanEditAsset( Entry ); // 専用のエディタがある場合だけ開ける。
		const bool bOpenFocused = bEnter && ImGui::IsItemFocused() && Entry.Path == State.SelectedPath; // 別のボタンの決定時に前の選択を開かない。
		if ( bPressed || bOpenFocused || ImGui::IsItemClicked( ImGuiMouseButton_Right ) )
		{
			State.SelectedPath = Entry.Path;
			if ( bEditable && ( bOpenFocused || ( bPressed && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) ) )
			{
				Open( State, OnOpen, Entry.Path );
			}
		}
		if ( State.bRevealCreated && Entry.Path == State.SelectedPath )
		{
			ImGui::SetScrollHereY();
			State.bRevealCreated = false;
		}
		// 配置できない種類も C++ の参照欄へ渡せる。受け取り側で種類を判定する。
		if ( ImGui::IsItemActive() && ImGui::BeginDragDropSource( ImGuiDragDropFlags_SourceNoPreviewTooltip ) )
		{
			ImGui::SetDragDropPayload( NDebugUI::WorldAssetPayloadType, *Entry.Path, static_cast<size_t>( Entry.Path.Len() ) + 1, ImGuiCond_Once );
			// ドロワーが途中で閉じても名前が途切れないよう、表示は受け取り側で行う。
			ImGui::EndDragDropSource();
			return;
		}
		if ( bGrid && ImGui::BeginItemTooltip() )
		{
			ImGui::TextUnformatted( UI_TEXT( Entry.Path ) );
			ImGui::TextColored( KindColor( Entry.Kind ), "%s  /  %s", NDebugUI::ToString( Entry.Kind ), UI_TEXT( NDebugUI::FormatBytes( Entry.Size ) ) );
			ImGui::EndTooltip();
		}
		if ( ImGui::BeginPopupContextItem( "##browsercontext" ) )
		{
			if ( IsEngineAsset( Entry.Path ) )
			{
				ImGui::TextDisabled( "%s", Text( "読み取り専用", "Read only" ) );
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "開く", "Open in editor" ), "Ctrl+E", false, bEditable ) )
			{
				Open( State, OnOpen, Entry.Path );
			}
			DrawShowInFileManager( State, Entry.Path, true );
			if ( ImGui::MenuItem( NEditorCulture::Text( "パスをコピー", "Copy path" ) ) )
			{
				ImGui::SetClipboardText( *Entry.Path );
			}
			// 専用のエディタがあるファイル（データアセット）だけ、改名・削除できる。エディタで開いているファイルは、先に閉じる（保存する）必要がある
			const bool bOpenInEditor = bEditable && IsOpenInEditor && IsOpenInEditor( Entry.Path ); // 編集中のアセットを保護する。
			ImGui::Separator();
			if ( ImGui::MenuItem( NEditorCulture::Text( "名前の変更", "Rename..." ), nullptr, false, bEditable && !bOpenInEditor ) )
			{
				State.Dialog = FAssetBrowserState::EDialog::Rename;
				State.bOpenDialogRequested = true;
				State.DialogPath = Entry.Path;
				State.RenameNewPath = Entry.Path;
				State.DialogReferences = NAssetReferences::FindReferences( *Assets, Entry.Path );
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "削除", "Delete..." ), nullptr, false, bEditable && !bOpenInEditor ) )
			{
				State.Dialog = FAssetBrowserState::EDialog::Delete;
				State.bOpenDialogRequested = true;
				State.DialogPath = Entry.Path;
				State.DialogReferences = NAssetReferences::FindReferences( *Assets, Entry.Path );
			}
			if ( bOpenInEditor && ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
			{
				ImGui::SetTooltip( NEditorCulture::Text( "編集中", "In use" ) );
			}
			ImGui::EndPopup();
		}
	};

	const float ListHeight = NMath::Max( ImGui::GetContentRegionAvail().y - ImGui::GetTextLineHeightWithSpacing(), 48.0f ); // 下端に件数か操作結果を表示する。
	if ( State.bRevealFolder && NumShown > 0 )
	{
		ImGui::SetNextWindowScroll( ImVec2( 0, 0 ) );
	}
	State.bRevealFolder = false;
	if ( NumShown == 0 )
	{
		if ( ImGui::BeginChild( "##browserempty", ImVec2( 0, ListHeight ) ) )
		{
			const char* Empty = State.Filter.IsEmpty() && State.Category == 0 ? Text( "アセットなし", "No assets" ) : Text( "該当なし", "No matches" ); // 一覧の中央に状態だけを示す。
			ImGui::SetCursorPos( ImVec2( NMath::Max( 0.0f, ( ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize( Empty ).x ) * 0.5f ), ListHeight * 0.45f ) );
			ImGui::TextDisabled( "%s", Empty );
			DrawFolderMenu( State, State.Folder, true );
		}
		ImGui::EndChild();
	}
	else if ( bGrid )
	{
		if ( ImGui::BeginChild( "##browsergrid", ImVec2( 0.0f, ListHeight ) ) )
		{
			constexpr float Spacing = 5.0f; // タイル間の横方向の間隔。
			const float Available = NMath::Max( ImGui::GetContentRegionAvail().x, 1.0f ); // スクロールバーを除く横幅。
			const int32 Columns = NMath::Max( 1, static_cast<int32>( ( Available + Spacing ) / ( 92.0f + Spacing ) ) ); // 一行に収まる数。
			const ImVec2 Size( NMath::Min( 112.0f, NMath::Floor( ( Available + Spacing ) / static_cast<float>( Columns ) - Spacing ) ), 102.0f ); // 余りを各列に均等に配る。
			ImGuiListClipper Rows; // 表示範囲の行だけアイコンと文字を描く。
			Rows.Begin( ( NumShown + Columns - 1 ) / Columns, Size.y + ImGui::GetStyle().ItemSpacing.y );
			if ( State.bRevealCreated )
			{
				for ( int32 Index = 0; Index < NumShown; ++Index )
				{
					if ( State.Entries[Visible[Index]].Path == State.SelectedPath )
					{
						Rows.IncludeItemByIndex( Index / Columns );
						break;
					}
				}
			}
			while ( Rows.Step() )
			{
				for ( int32 Row = Rows.DisplayStart; Row < Rows.DisplayEnd; ++Row )
				{
					for ( int32 Column = 0; Column < Columns && Row * Columns + Column < NumShown; ++Column )
					{
						const FAssetBrowserEntry& Entry = State.Entries[Visible[Row * Columns + Column]]; // 絞り込み後のタイル。
						if ( Column )
						{
							ImGui::SameLine( 0.0f, Spacing );
						}
						ImGui::PushID( UI_TEXT( Entry.Path ) );
						HandleEntry( Entry, DrawAssetTile( Entry, Size, Entry.Path == State.SelectedPath ) );
						ImGui::PopID();
					}
				}
			}
			DrawFolderMenu( State, State.Folder, true );
		}
		ImGui::EndChild();
	}
	else if ( ImGui::BeginTable( "##browsertable", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable, ImVec2( 0.0f, ListHeight ) ) )
	{
		ImGui::TableSetupScrollFreeze( 0, 1 );
		ImGui::TableSetupColumn( NEditorCulture::Text( "パス", "Path" ), ImGuiTableColumnFlags_WidthStretch, 3.0f );
		ImGui::TableSetupColumn( NEditorCulture::Text( "種類", "Type" ), ImGuiTableColumnFlags_WidthFixed, 110.0f );
		ImGui::TableSetupColumn( NEditorCulture::Text( "サイズ", "Size" ), ImGuiTableColumnFlags_WidthFixed, 70.0f );
		ImGui::TableHeadersRow();
		ImGuiListClipper Rows; // 表も画面内の行を優先し、指定された項目だけ画面外でも処理する。
		Rows.Begin( NumShown );
		if ( State.bRevealCreated )
		{
			for ( int32 Row = 0; Row < NumShown; ++Row )
			{
				if ( State.Entries[Visible[Row]].Path == State.SelectedPath )
				{
					Rows.IncludeItemByIndex( Row );
					break;
				}
			}
		}
		while ( Rows.Step() )
		{
			for ( int32 Row = Rows.DisplayStart; Row < Rows.DisplayEnd; ++Row )
			{
				const FAssetBrowserEntry& Entry = State.Entries[Visible[Row]]; // 表示対象のファイル。
				ImGui::PushID( UI_TEXT( Entry.Path ) );
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex( 0 );
				const bool bEditable = CanEditAsset( Entry ); // 開けない項目は表では淡い文字にする。
				if ( !bEditable )
				{
					ImGui::PushStyleColor( ImGuiCol_Text, ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
				}
				const bool bPressed = ImGui::Selectable( UI_TEXT( Entry.Path ), Entry.Path == State.SelectedPath, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick ); // 行全体で操作を受ける。
				if ( !bEditable )
				{
					ImGui::PopStyleColor();
				}
				HandleEntry( Entry, bPressed );
				ImGui::TableSetColumnIndex( 1 );
				ImGui::TextColored( KindColor( Entry.Kind ), "%s", NDebugUI::ToString( Entry.Kind ) );
				ImGui::TableSetColumnIndex( 2 );
				ImGui::TextUnformatted( UI_TEXT( NDebugUI::FormatBytes( Entry.Size ) ) );
				ImGui::PopID();
			}
		}
		DrawFolderMenu( State, State.Folder, true );
		ImGui::EndTable();
	}
	if ( State.StatusMessage.IsEmpty() )
	{
		ImGui::TextDisabled( "%d %s", NumShown, Text( "アイテム", "items" ) );
	}
	else
	{
		if ( State.bStatusIsError )
		{
			ImGui::TextColored( ImVec4( 1.0f, 0.5f, 0.45f, 1.0f ), "%s", UI_TEXT( State.StatusMessage ) );
		}
		else
		{
			ImGui::TextDisabled( "%s", UI_TEXT( State.StatusMessage ) );
		}
	}
	ImGui::EndGroup();
	DrawManageDialog( State, *Assets );
	DrawNewFolderDialog( State );
}
