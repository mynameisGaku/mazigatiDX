// SPDX-License-Identifier: MIT
#include "Library/DebugUI/Common/EditorCulture.h"
#include "EditorWorkspace.h"
#include "Source/LiveCoding/EditorLiveCoding.h"
#include "Source/Play/EditorPlaySession.h"
#include "Library/DebugUI/Asset/AssetTools.h"
#include "Library/Framework/Engine/BackendInfo.h"
#include "Library/DebugUI/Log/ConsoleWindow.h"
#include "Library/Math/MathUtils.h"
#include "VendorModules/ImGui/imgui.h"
#include "VendorModules/ImGui/imgui_internal.h"

namespace
{
	// 閉じている間も左側のドック先を登録し、最初に開いたときだけ幅を使う。
	void DockPlacement( ImGuiID Upper, ImGuiID* Scene )
	{
		ImGuiID Placement = 0; // アクターを配置するための独立したタブ。
		ImGui::DockBuilderSplitNode( Upper, ImGuiDir_Left, 0.21f, &Placement, Scene );
		ImGui::DockBuilderDockWindow( "###PlaceActors", Placement );
	}

	// 既存のウィンドウ名で各編集画面を接続する。
	void BuildLayout( ImGuiID Root, const ImGuiViewport& View )
	{
		ImGui::DockBuilderRemoveNode( Root );
		ImGui::DockBuilderAddNode( Root, ImGuiDockNodeFlags_DockSpace );
		ImGui::DockBuilderSetNodeSize( Root, View.WorkSize );
		ImGuiID Center = 0; // 編集中のワールドを最も広く取る。
		ImGuiID Right = 0; // 選択対象とそのプロパティ。
		ImGuiID Inspector = 0; // 選択したオブジェクトの詳細。
		ImGuiID Top = 0; // 階層と選択。
		ImGuiID Content = 0; // プロジェクトのファイルと検査結果。
		ImGuiID Upper = 0; // 下部のコンテンツを除く、配置パネルとビューポート。
		ImGuiID Scene = 0; // ワールドの編集領域。
		ImGui::DockBuilderSplitNode( Root, ImGuiDir_Right, 0.20f, &Right, &Center );
		ImGui::DockBuilderSplitNode( Right, ImGuiDir_Up, 0.315f, &Top, &Inspector );
		ImGui::DockBuilderSplitNode( Center, ImGuiDir_Down, 0.35f, &Content, &Upper );
		DockPlacement( Upper, &Scene );
		ImGui::DockBuilderDockWindow( "###World Editor", Scene );
		ImGui::DockBuilderGetNode( Scene )->LocalFlags |= ImGuiDockNodeFlags_HiddenTabBar;
		ImGui::DockBuilderDockWindow( "###EditorLog", Content );
		ImGui::DockBuilderDockWindow( "###World Outliner", Top );
		ImGui::DockBuilderDockWindow( "###World Inspector", Inspector );
		ImGui::DockBuilderDockWindow( "###Project", Content );
		ImGui::DockBuilderDockWindow( "###World Assets", Content );
		ImGui::DockBuilderDockWindow( "###World Issues", Content );
		ImGui::DockBuilderFinish( Root );
	}

	// 一覧が背後にあれば手前に出し、表示中なら閉じる。編集内容と検索条件は保持する。
	void ToggleContent( FAssetToolsState& Tools )
	{
		const ImGuiWindow* Browser = ImGui::FindWindowByName( "###Project" ); // ほかのタブが手前にあるかも調べる。
		if ( Tools.bShowBrowser && Browser && !Browser->Hidden && !Browser->Collapsed )
		{
			Tools.bShowBrowser = false;
			return;
		}
		Tools.bShowBrowser = true;
		if ( Browser )
		{
			ImGui::SetWindowCollapsed( "###Project", false );
			ImGui::SetWindowFocus( "###Project" );
		}
	}
	// 保存や配置の記号を線で描く。画面倍率と現在位置に合わせ、画像ファイルを追加しない。
	enum class EToolIcon
	{
		Save, // ワールドを保存。
		Folder, // コンテンツブラウザの表示を切り替える。
		Add, // アクターの配置を開く。
		Material, // マテリアルを編集。
		Step, // 一時停止中に1フレーム進める。
		Pause, // ゲームを一時停止。
		Stop, // ゲームの停止または起動の取り消し。
		Play // ゲームを開始または再開。
	};

	// 上部と下部の小型ボタン。文字がない場合もツールチップで対象を示す。
	bool ToolButton( EToolIcon Icon, const char* Hint, const char* Label = nullptr )
	{
		ImGui::PushID( static_cast<int>( Icon ) );
		const float Height = ImGui::GetFrameHeight() + 4.0f; // 隣の項目と中央をそろえる。
		const float Width = Height + ( Label ? ImGui::CalcTextSize( Label ).x + 6.0f : 2.0f ); // 名前の分だけ広げる。
		const bool bPressed = ImGui::Button( "##command", ImVec2( Width, Height ) ); // 表示言語から独立した識別子。
		const ImVec2 Start = ImGui::GetItemRectMin(); // 記号の左上を基準に配置する。
		const auto P = [Start, Height]( float X, float Y ) { return ImVec2( Start.x + Height * 0.5f + X, Start.y + Height * 0.5f + Y ); };
		auto& Draw = *ImGui::GetWindowDrawList(); // 小さな領域で読み取れる単純な記号。
		const ImU32 Ink = ImGui::GetColorU32( ImGuiCol_Text ); // 無効なときは自動的に暗くなる。
		const ImU32 Dark = ImGui::GetColorU32( ImGuiCol_FrameBg ); // 記号の内側。
		const ImU32 Green = ImGui::GetColorU32( ImVec4( 0.56f, 0.82f, 0.27f, 1 ) ); // 実行と追加。
		switch ( Icon )
		{
		case EToolIcon::Save:
			Draw.AddRectFilled( P( -7, -7 ), P( 7, 7 ), Ink, 1.5f );
			Draw.AddRectFilled( P( -4, -7 ), P( 4, -2 ), Dark );
			Draw.AddRectFilled( P( -5, 1 ), P( 5, 7 ), Dark );
			Draw.AddLine( P( -3, 4 ), P( 3, 4 ), Ink );
			break;
		case EToolIcon::Folder:
			Draw.AddRectFilled( P( -8, -4 ), P( 8, 6 ), Ink, 1 );
			Draw.AddRectFilled( P( -8, -6 ), P( -2, -2 ), Ink );
			Draw.AddLine( P( -8, -2 ), P( 8, -2 ), Dark );
			break;
		case EToolIcon::Add:
			Draw.AddQuadFilled( P( -8, -4 ), P( -1, -8 ), P( 6, -4 ), P( -1, 0 ), Ink );
			Draw.AddQuadFilled( P( -8, -3 ), P( -2, 1 ), P( -2, 7 ), P( -8, 3 ), Ink );
			Draw.AddQuadFilled( P( 0, 1 ), P( 6, -3 ), P( 6, 3 ), P( 0, 7 ), Ink );
			Draw.AddCircleFilled( P( 5, 4 ), 6, Dark );
			Draw.AddLine( P( 5, 0 ), P( 5, 8 ), Green, 2 );
			Draw.AddLine( P( 1, 4 ), P( 9, 4 ), Green, 2 );
			break;
		case EToolIcon::Material:
			Draw.AddCircleFilled( P( 0, 0 ), 7.5f, IM_COL32( 91, 94, 97, 255 ) );
			Draw.AddCircleFilled( P( -1, -1 ), 6.0f, Ink );
			Draw.AddCircleFilled( P( -3, -3 ), 2.0f, IM_COL32_WHITE );
			break;
		case EToolIcon::Step:
			Draw.AddTriangleFilled( P( -6, -6 ), P( 3, 0 ), P( -6, 6 ), Ink );
			Draw.AddRectFilled( P( 4, -6 ), P( 7, 6 ), Ink );
			break;
		case EToolIcon::Play:
			Draw.AddTriangleFilled( P( -5, -7 ), P( 7, 0 ), P( -5, 7 ), Green );
			break;
		case EToolIcon::Pause:
			Draw.AddRectFilled( P( -5, -6 ), P( -1, 6 ), Ink );
			Draw.AddRectFilled( P( 1, -6 ), P( 5, 6 ), Ink );
			break;
		case EToolIcon::Stop:
			Draw.AddRectFilled( P( -6, -6 ), P( 6, 6 ), ImGui::GetColorU32( ImVec4( 0.95f, 0.31f, 0.29f, 1 ) ), 1 );
			break;
		}
		if ( Label )
		{
			Draw.AddText( ImVec2( Start.x + Height, Start.y + ( Height - ImGui::GetFontSize() ) * 0.5f ), Ink, Label );
		}
		ImGui::SetItemTooltip( "%s", Hint );
		ImGui::PopID();
		return bPressed;
	}

	// 編集中のワールドを別ウィンドウで再生する。ボタンとキーで同じ状態を確認し、同時に複数の操作を送らない。
	void DrawPlayControls( FAssetToolsState& Tools, CEditorPlaySession& Play )
	{
		using NEditorCulture::Text;
		const auto& World = Tools.WorldEditor; // 再生元の編集状態を確認する。
		const bool bRunning = Play.IsRunning(); // 起動中も二重に開始できない。
		const bool bStopping = Play.IsStopping(); // ゲームが終了するまで次の起動を待つ。
		const bool bCanStop = bRunning && !bStopping; // 起動中のキャンセルにも使う。
		const bool bReady = bCanStop && Play.IsReady(); // ゲームが入力を受け取れる期間。
		const bool bPaused = bReady && Play.IsPaused(); // 一時停止中だけコマ送りできる。
		const bool bCanStart = !bRunning && !bStopping && Tools.bShowWorldEditor && !World.Session.IsGizmoDragging(); // 変形途中の状態を複製しない。
		const bool bEditing = ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive() || ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopup ); // 文字入力やメニューの取り消しを優先する。
		const bool bUseKeys = !bEditing && !ImGui::GetDragDropPayload() && World.MouseMode == FWorldEditorState::EMouseMode::None; // 配置やドラッグ中のキーはビューポートに渡す。
		const bool bStopKey = bRunning && bUseKeys && ImGui::IsKeyChordPressed( ImGuiKey_Escape ); // 後続のワールド編集で選択が解除されるのを防ぐ。
		if ( bStopKey )
		{
			ImGui::SetKeyOwner( ImGuiKey_Escape, ImGui::GetID( "##PlayStop" ), ImGuiInputFlags_LockUntilRelease );
		}

		ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( ImGuiCol_FrameBg ) );
		ImGui::BeginDisabled( !bCanStart && !bReady );
		const char* Hint = bPaused ? Text( "再開   Pause", "Resume   Pause" ) : Text( "一時停止   Pause", "Pause Game   Pause" ); // 先頭のボタンは状態に合わせて役割が変わる。
		const bool bPrimary = ToolButton( bRunning && !bPaused ? EToolIcon::Pause : EToolIcon::Play, bRunning ? Hint : Text( "新しいウィンドウでプレイ   Alt+P", "Play in New Window   Alt+P" ) ); // 開始、一時停止、再開。
		ImGui::EndDisabled();
		ImGui::SameLine( 0, 1 );
		ImGui::BeginDisabled( !bPaused );
		const bool bStep = ToolButton( EToolIcon::Step, Text( "1 フレーム進める", "Advance One Frame" ) ); // 進めた後も停止を維持する。
		ImGui::EndDisabled();
		ImGui::SameLine( 0, 1 );
		ImGui::BeginDisabled( !bCanStop );
		const bool bStop = ToolButton( EToolIcon::Stop, bCanStop && !bReady ? Text( "起動をキャンセル   Esc", "Cancel Launch   Esc" ) : Text( "停止   Esc", "Stop   Esc" ) ); // 編集パネルを閉じても停止できる。
		ImGui::EndDisabled();
		ImGui::PopStyleColor();
		if ( bStopping || ( bRunning && !bReady ) )
		{
			ImGui::SameLine( 0, 8 );
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled( "%s", bStopping ? Text( "停止中…", "Stopping…" ) : Text( "起動中…", "Starting…" ) );
		}

		if ( bCanStop && ( bStop || bStopKey ) )
		{
			Play.Stop();
		}
		else if ( bPaused && bStep )
		{
			Play.Step();
		}
		else if ( bReady && ( bPrimary || ( bUseKeys && ImGui::IsKeyChordPressed( ImGuiKey_Pause ) ) ) )
		{
			if ( bPaused )
			{
				Play.Resume();
			}
			else
			{
				Play.Pause();
			}
		}
		else if ( bCanStart && ( bPrimary || ( bUseKeys && ImGui::IsKeyChordPressed( ImGuiMod_Alt | ImGuiKey_P ) ) ) )
		{
			Play.Start( Tools.WorldEditor );
		}
	}

	// ワールドの名前と、編集対象に直接作用する操作を上端に置く。
	void DrawMainToolbar( FAssetToolsState& Tools, ImGuiViewport* View, ImGuiWindowFlags Flags, CEditorPlaySession& Play )
	{
		using NEditorCulture::Text;
		auto& World = Tools.WorldEditor; // 階層や詳細と同じ文書を操作する。
		auto& Session = World.Session; // 開いているワールドの選択、変換、履歴。
		const bool bDirty = Session.Document.IsDirty(); // 未保存はファイル名に印を付ける。
		if ( ImGui::BeginViewportSideBar( "##LevelTab", View, ImGuiDir_Up, ImGui::GetFrameHeight() + 4, Flags ) )
		{
			const FString Name = Session.FilePath.IsEmpty() ? FString( Text( "名称未設定", "Untitled" ) ) : Session.FilePath.Mid( Session.FilePath.FindLast( "/" ) + 1 ); // ワールドの表示名。
			ImGui::SetCursorPosX( 35 );
			const auto Pos = ImGui::GetCursorScreenPos(); // 現在のワールドを示すタブ。
			auto& Draw = *ImGui::GetWindowDrawList();
			Draw.AddRectFilled( Pos, ImVec2( Pos.x + NMath::Max( 184.0f, ImGui::CalcTextSize( *Name ).x + 52.0f ), Pos.y + ImGui::GetFrameHeight() + 3 ), ImGui::GetColorU32( ImGuiCol_WindowBg ), 4.0f, ImDrawFlags_RoundCornersTop );
			Draw.AddTriangleFilled( ImVec2( Pos.x + 8, Pos.y + 15 ), ImVec2( Pos.x + 15, Pos.y + 5 ), ImVec2( Pos.x + 22, Pos.y + 15 ), IM_COL32( 242, 180, 63, 255 ) );
			ImGui::SetCursorPosX( 64 );
			ImGui::AlignTextToFramePadding();
			ImGui::Text( "%s%s", *Name, bDirty ? " *" : "" );
			ImGui::SetItemTooltip( "%s", *Session.FilePath );
		}
		ImGui::End();
		ImGui::PushStyleColor( ImGuiCol_WindowBg, ImGui::GetStyleColorVec4( ImGuiCol_TabSelected ) );
		if ( ImGui::BeginViewportSideBar( "##LevelToolbar", View, ImGuiDir_Up, ImGui::GetFrameHeight() + 10, Flags ) )
		{
			ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0, 0, 0, 0 ) );
			if ( ToolButton( EToolIcon::Save, Text( "ワールドを保存   Ctrl+S", "Save World   Ctrl+S" ) ) )
			{
				Tools.bShowWorldEditor = true;
				if ( Session.FilePath.IsEmpty() )
				{
					World.bRequestOpenSaveAsPopup = true;
				}
				else
				{
					NDebugUI::SaveWorldFile( World );
				}
			}
			ImGui::SameLine( 0, 10 );
			ImGui::SetNextItemWidth( 138 );
			const char* Selection = Text( "選択モード", "Select Mode" ); // オブジェクトの選択へ戻す。
			const char* Modeling = Text( "メッシュ編集", "Edit Mesh" ); // 選択中のメッシュだけを編集する。
			if ( ImGui::BeginCombo( "##mode", Session.IsMeshEditing() ? Modeling : Selection ) )
			{
				const auto* Object = Session.Document.Get().FindObject( Session.GetPrimary() ); // 形状を持つ場合だけ編集できる。
				if ( ImGui::Selectable( Selection, !Session.IsMeshEditing() ) && Session.IsMeshEditing() )
				{
					Session.EndMeshEdit();
				}
				ImGui::BeginDisabled( !Object || !Object->Mesh.IsSet() );
				if ( ImGui::Selectable( Modeling, Session.IsMeshEditing() ) && !Session.IsMeshEditing() )
				{
					Session.BeginMeshEdit( Session.GetPrimary() );
				}
				ImGui::EndDisabled();
				ImGui::EndCombo();
			}
			ImGui::SameLine( 0, 12 );
			if ( ToolButton( EToolIcon::Add, Text( "アクターを配置", "Place Actors" ) ) )
			{
				Tools.bShowWorldEditor = true;
				World.bShowPlacement = !World.bShowPlacement;
			}
			ImGui::SameLine();
			if ( ToolButton( EToolIcon::Folder, Text( "コンテンツブラウザ", "Content Browser" ) ) )
			{
				ToggleContent( Tools );
			}
			ImGui::SameLine();
			if ( ToolButton( EToolIcon::Material, Text( "マテリアル", "Materials" ) ) )
			{
				Tools.bShowMaterialEditor = true;
			}
			ImGui::PopStyleColor();
			ImGui::SameLine( 0, 14 );
			DrawPlayControls( Tools, Play );
		}
		ImGui::End();
		ImGui::PopStyleColor();
	}

}

void NEditorWorkspace::ApplyStyle()
{
	if ( !ImGui::GetCurrentContext() )
	{
		return;
	}
	auto& Style = ImGui::GetStyle(); // ゲームや見本の ImGui とは別のコンテキスト。
	Style.FramePadding = ImVec2( 5, 2 );
	Style.ItemSpacing = ImVec2( 4, 3 );
	Style.WindowPadding = ImVec2( 5, 5 );
	Style.TabRounding = 3;
	Style.FrameRounding = 3;
	Style.GrabRounding = 3;
	Style.FontScaleMain = 0.85f; // OS の画面倍率は保ち、エディターの文字だけを小さくする。
	Style.ScrollbarSize = 10;
	Style.WindowBorderSize = 1;
	Style.DockingSeparatorSize = 3;
	Style.DockingNodeHasCloseButton = false; // タブとドックで閉じるボタンが二重に並ぶのを防ぐ。
	auto* Colors = Style.Colors; // 明度ごとに領域と操作の状態を区別する。
	const auto Gray = []( int Value ) { return ImGui::ColorConvertU32ToFloat4( IM_COL32( Value, Value, Value, 255 ) ); };
	const ImVec4 Accent = ImGui::ColorConvertU32ToFloat4( IM_COL32( 0, 112, 224, 255 ) ); // アクティブな操作。
	Colors[ImGuiCol_Text] = Gray( 202 );
	Colors[ImGuiCol_TextDisabled] = Gray( 151 );
	Colors[ImGuiCol_WindowBg] = Colors[ImGuiCol_PopupBg] = Gray( 36 );
	Colors[ImGuiCol_TitleBg] = Colors[ImGuiCol_MenuBarBg] = Colors[ImGuiCol_DockingEmptyBg] = Gray( 21 );
	Colors[ImGuiCol_Tab] = Colors[ImGuiCol_TabDimmed] = Gray( 21 );
	Colors[ImGuiCol_TabSelected] = Colors[ImGuiCol_TabDimmedSelected] = Gray( 36 );
	Colors[ImGuiCol_TabSelectedOverline] = Colors[ImGuiCol_TabDimmedSelectedOverline] = Gray( 36 );
	Colors[ImGuiCol_CheckMark] = Colors[ImGuiCol_SliderGrab] = Accent;
	Colors[ImGuiCol_TitleBgActive] = Colors[ImGuiCol_TableHeaderBg] = Gray( 47 );
	Colors[ImGuiCol_FrameBg] = Colors[ImGuiCol_Border] = Colors[ImGuiCol_Separator] = Gray( 15 );
	Colors[ImGuiCol_Button] = Gray( 49 );
	Colors[ImGuiCol_ButtonHovered] = Colors[ImGuiCol_TabHovered] = Colors[ImGuiCol_HeaderHovered] = Colors[ImGuiCol_FrameBgHovered] = Gray( 76 );
	Colors[ImGuiCol_Header] = ImGui::ColorConvertU32ToFloat4( IM_COL32( 64, 87, 111, 255 ) );
	Colors[ImGuiCol_HeaderActive] = Colors[ImGuiCol_ButtonActive] = Accent;
}

bool NEditorWorkspace::Draw( FAssetToolsState& Tools, bool bReset, FConsoleWindowState& Console, bool& bShowLog, CEditorLiveCoding& LiveCoding, CEditorPlaySession& Play )
{
	bool bToggleConsole = false; // 常に既存のコンソールと同じ履歴と入力欄を使う。
	auto* View = ImGui::GetMainViewport(); // メニュー、操作欄、編集領域を同じ画面で分ける。
	const auto& IO = ImGui::GetIO(); // 文字入力中にショートカットを奪わない。
	if ( !IO.WantTextInput && ImGui::Shortcut( ImGuiMod_Ctrl | ImGuiKey_Space, ImGuiInputFlags_RouteGlobal ) )
	{
		ToggleContent( Tools );
	}
	const ImGuiWindowFlags Flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoDocking; // 操作欄を画面下に固定する。
	using NEditorCulture::Text;
	ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 6, 2 ) );
	DrawMainToolbar( Tools, View, Flags, Play );
	if ( ImGui::BeginViewportSideBar( "##EditorStatus", View, ImGuiDir_Down, ImGui::GetFrameHeight() + 8, Flags ) )
	{
		ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0, 0, 0, 0 ) );
		if ( ToolButton( EToolIcon::Folder, "Ctrl+Space", Text( "コンテンツドロワー", "Content Drawer" ) ) )
		{
			ToggleContent( Tools );
		}
		ImGui::SameLine();
		if ( ImGui::Button( Text( "出力ログ", "Output Log" ) ) )
		{
			bShowLog = true;
			if ( ImGui::FindWindowByName( "###EditorLog" ) )
			{
				ImGui::SetWindowFocus( "###EditorLog" );
			}
		}
		ImGui::SameLine();
		bToggleConsole = ImGui::Button( ">_  Cmd" );
		ImGui::SetItemTooltip( "%s", Text( "コンソール   F3", "Console   F3" ) );
		ImGui::PopStyleColor();
		ImGui::SameLine();
		const float CompileWidth = ImGui::GetFrameHeight() * 2.0f + 4.0f; // 右端のコンパイルと矢印の幅。
		const float CommandWidth = ImGui::GetContentRegionAvail().x - CompileWidth - ImGui::GetStyle().ItemSpacing.x; // 狭い画面では入力欄から縮める。
		const bool bShowSummary = CommandWidth > 320.0f; // 未保存の表示を出しても入力できる幅。
		if ( CommandWidth >= 64.0f )
		{
			ImGui::SetNextItemWidth( NMath::Min( CommandWidth - ( bShowSummary ? 208.0f : 0.0f ), 310.0f ) );
			NDebugUI::DrawConsoleCommandLine( Console );
			ImGui::SameLine();
		}
		const float Right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - CompileWidth; // 最後のボタンの左端。
		if ( bShowSummary )
		{
			ImGui::SetCursorPosX( Right - 198.0f );
			ImGui::AlignTextToFramePadding();
			const bool bDirty = Tools.WorldEditor.Session.Document.IsDirty() || Tools.SpriteSheet.Document.IsDirty() || Tools.ModelAnimation.Document.IsDirty() || Tools.EffectEditor.Document.IsDirty() || Tools.SoundEditor.bDirty || Tools.MaterialEditor.bDirty || Tools.AIEditor.Blackboard.IsDirty() || Tools.AIEditor.StateMachine.IsDirty() || Tools.AIEditor.BehaviorTree.IsDirty(); // 閉じたタブに残る変更も含める。
			ImGui::TextDisabled( "%s     %.0f FPS     %s", *NBackendInfo::GetName(), IO.Framerate, bDirty ? Text( "未保存", "Modified" ) : Text( "変更なし", "No changes" ) );
			ImGui::SameLine();
		}
		ImGui::SetCursorPosX( Right );
		LiveCoding.DrawCompileButton();
	}
	ImGui::End();
	ImGui::PopStyleVar();
	if ( ( IO.ConfigFlags & ImGuiConfigFlags_DockingEnable ) == 0 )
	{
		return bToggleConsole;
	}
	const ImGuiID Root = ImHashStr( "MazigatiEditorWorkspace" ); // 再起動しても保存済みの分割と結び付く識別子。
	if ( bReset || !ImGui::DockBuilderGetNode( Root ) )
	{
		BuildLayout( Root, *View );
	}
	else if ( !ImGui::FindWindowByName( "###PlaceActors" ) && !ImGui::FindWindowSettingsByID( ImHashStr( "###PlaceActors" ) ) )
	{
		// 以前の配置を残したまま、新しいタブのドック先だけを補う。
		if ( const auto* Central = ImGui::DockBuilderGetCentralNode( Root ) )
		{
			DockPlacement( Central->ID, nullptr );
			ImGui::DockBuilderFinish( Root );
		}
	}
	ImGui::DockSpaceOverViewport( Root, View );
	return bToggleConsole;
}
