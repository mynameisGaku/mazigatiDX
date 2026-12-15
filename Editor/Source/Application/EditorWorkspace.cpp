// SPDX-License-Identifier: MIT
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/DebugUI/Common/EditorCommon.h"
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
		PlayWindow, // 別窓でプレイ。
		Simulate, // 自由カメラで開始。
		Eject, // 操作対象から離れる。
		Possess, // 操作対象へ戻る。
		PlayOptions, // プレイ方式を選ぶ。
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
		case EToolIcon::PlayWindow:
			Draw.AddRect( P( -8, -7 ), P( 8, 7 ), Ink, 1.5f );
			Draw.AddLine( P( -7, -4 ), P( 7, -4 ), Ink );
			Draw.AddTriangleFilled( P( -3, -2 ), P( 4, 1.5f ), P( -3, 5 ), Green );
			break;
		case EToolIcon::Simulate:
			Draw.AddCircle( P( 0, 0 ), 7, Ink, 20, 1.5f );
			Draw.AddTriangleFilled( P( -2, -4 ), P( 4, 0 ), P( -2, 4 ), Green );
			break;
		case EToolIcon::Eject:
			Draw.AddTriangleFilled( P( -7, 2 ), P( 0, -6 ), P( 7, 2 ), Ink );
			Draw.AddRectFilled( P( -7, 4 ), P( 7, 6 ), Ink );
			break;
		case EToolIcon::Possess:
			Draw.AddCircleFilled( P( 0, -4 ), 3.5f, Ink );
			Draw.AddRectFilled( P( -6, 1 ), P( 6, 7 ), Ink, 3.0f, ImDrawFlags_RoundCornersTop );
			break;
		case EToolIcon::PlayOptions:
			Draw.AddCircleFilled( P( 0, -5 ), 1.5f, Ink );
			Draw.AddCircleFilled( P( 0, 0 ), 1.5f, Ink );
			Draw.AddCircleFilled( P( 0, 5 ), 1.5f, Ink );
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

	// 三点ボタンから選んだ方式でそのまま起動する。ビューポート非対応のときは別窓だけを選べる。
	bool DrawPlayMenu( CEditorPlaySession::EMode& Mode, bool bCanEmbed, bool bCanStart )
	{
		using EMode = CEditorPlaySession::EMode;
		using NEditorCulture::Text;
		ImGui::SameLine( 0, 1 );
		ImGui::BeginDisabled( !bCanStart );
		if ( ToolButton( EToolIcon::PlayOptions, Text( "プレイ オプション", "Play Options" ) ) )
		{
			ImGui::OpenPopup( "##PlayModes" );
		}
		ImGui::EndDisabled();
		if ( !ImGui::IsPopupOpen( "##PlayModes" ) )
		{
			return false;
		}
		ImGui::SetNextWindowPos( ImVec2( ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 2.0f ), ImGuiCond_Appearing );
		bool bSelected = false; // 選択せず閉じた場合は再生しない。
		if ( ImGui::BeginPopup( "##PlayModes" ) )
		{
			if ( ImGui::MenuItem( Text( "選択ビューポート", "Selected Viewport" ), Mode == EMode::Viewport ? "Alt+P" : nullptr, Mode == EMode::Viewport, bCanEmbed && bCanStart ) )
			{
				Mode = EMode::Viewport;
				bSelected = true;
			}
			if ( ImGui::MenuItem( Text( "新しいウィンドウ", "New Window" ), Mode == EMode::NewWindow ? "Alt+P" : nullptr, Mode == EMode::NewWindow, bCanStart ) )
			{
				Mode = EMode::NewWindow;
				bSelected = true;
			}
			ImGui::Separator();
			if ( ImGui::MenuItem( Text( "シミュレート", "Simulate" ), "Alt+S", false, bCanEmbed && bCanStart ) )
			{
				Mode = EMode::Simulate;
				bSelected = true;
			}
			ImGui::EndPopup();
		}
		return bSelected;
	}

	// ゲーム画面のドラッグ中も再生操作は受け付け、入力欄、メニュー、配置と編集の操作には割り込まない。
	bool CanUsePlayKeys( const FWorldEditorState& World, bool bViewport )
	{
		const auto* ActiveWindow = ImGui::GetCurrentContext()->ActiveIdWindow; // 前のフレームで押し始めた項目のウィンドウ。
		const bool bPlaying = bViewport && ActiveWindow && ImGui::GetActiveID() == ImHashStr( "##PlaySurface", 0, ActiveWindow->ID ); // 再生中の画面を押している場合だけ許可する。
		return !ImGui::GetIO().WantTextInput && ( !ImGui::IsAnyItemActive() || bPlaying ) && !ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopup ) && !ImGui::GetDragDropPayload() && World.MouseMode == FWorldEditorState::EMouseMode::None;
	}

	// キーを押した瞬間に一度だけ反応し、同じ入力をワールド編集へ渡さない。
	bool ConsumeShortcut( ImGuiKey Key, ImGuiKeyChord Modifiers = 0 )
	{
		if ( !ImGui::IsKeyChordPressed( Modifiers | Key ) )
		{
			return false;
		}
		ImGui::SetKeyOwner( Key, ImGui::GetID( "##WorkspaceCommands" ), ImGuiInputFlags_LockUntilRelease );
		return true;
	}

	constexpr const char* DrawerSettings = "ContentDrawer"; // プロジェクトの ImGui 配置ファイルに同居する設定。

	// 開く途中のウィンドウ寸法は保存しない。画面の解像度が変わっても、指定した高さの割合だけを再現する。
	void RegisterDrawerSettings()
	{
		if ( ImGui::FindSettingsHandler( DrawerSettings ) )
		{
			return;
		}

		// 配置の最終書き込みはエディター本体の終了後に行われるため、この値だけ ImGui と同じ寿命にする。
		auto* Height = IM_NEW( int32 )( 330 ); // 画面の高さを 1000 とした整数。小数点の地域設定に依存しない。
		ImGuiSettingsHandler Handler; // ドロワーの開閉や検索語は次回起動に持ち越さない。
		Handler.TypeName = DrawerSettings;
		Handler.TypeHash = ImHashStr( DrawerSettings );
		Handler.UserData = Height;
		Handler.ReadOpenFn = []( ImGuiContext*, ImGuiSettingsHandler* Settings, const char* Name ) -> void*
		{
			return FString( Name ) == "Layout" ? Settings->UserData : nullptr;
		};
		Handler.ReadLineFn = []( ImGuiContext*, ImGuiSettingsHandler*, void* Entry, const char* Line )
		{
			const FString Text( Line ); // 未知の設定や破損した数値は読み飛ばす。
			if ( Text.StartsWith( "Height=" ) )
			{
				const auto Value = Text.Mid( 7 ).TryParseInt(); // 画面外に広がる値は採用しない。
				if ( Value && *Value > 0 && *Value <= 900 )
				{
					*static_cast<int32*>( Entry ) = static_cast<int32>( *Value );
				}
			}
		};
		Handler.WriteAllFn = []( ImGuiContext*, ImGuiSettingsHandler* Settings, ImGuiTextBuffer* Out )
		{
			Out->appendf( "[%s][Layout]\nHeight=%d\n\n", Settings->TypeName, *static_cast<int32*>( Settings->UserData ) );
		};
		ImGui::AddSettingsHandler( &Handler );
		ImGuiContextHook Release; // 配置を書き出した後に解放する。
		Release.Type = ImGuiContextHookType_Shutdown;
		Release.UserData = Height;
		Release.Callback = []( ImGuiContext*, ImGuiContextHook* Hook ) { IM_DELETE( static_cast<int32*>( Hook->UserData ) ); };
		ImGui::AddContextHook( ImGui::GetCurrentContext(), &Release );
	}

	// 入力を戻す場合だけ、開く直前まで表示されていたパネルへフォーカスを返す。
	void CloseContentDrawer( FContentDrawerState& Drawer, bool bReturnFocus )
	{
		Drawer.bOpen = false;
		Drawer.Browser.bFocusSearch = false;
		if ( bReturnFocus && Drawer.ReturnWindow )
		{
			if ( ImGuiWindow* Previous = ImGui::FindWindowByID( Drawer.ReturnWindow ); Previous && Previous->WasActive && !Previous->Hidden )
			{
				ImGui::FocusWindow( Previous );
			}
		}
		Drawer.ReturnWindow = 0;
	}

	// 固定タブが開いていればそのまま手前へ出す。閉じていれば、ダイアログや走査結果を除く表示設定を引き継ぐ。
	void DockContentDrawer( FAssetToolsState& Tools, FContentDrawerState& Drawer )
	{
		auto& Target = Tools.Browser; // 配置は既存の Project タブを再利用する。
		if ( !Tools.bShowBrowser )
		{
			const auto& From = Drawer.Browser; // 新しいタブを開いても一時表示側の設定を残す。
			Target.ScannedRoot = From.ScannedRoot;
			Target.LastScanTime = -100.0;
			Target.Filter = From.Filter;
			Target.Folder = From.Folder;
			Target.Back = From.Back;
			Target.Forward = From.Forward;
			Target.Category = From.Category;
			Target.bShowEngineMaterials = From.bShowEngineMaterials;
			Target.ViewMode = From.ViewMode;
			Target.SelectedPath = From.SelectedPath;
			Target.bRevealFolder = true;
			Target.bRevealCreated = !Target.SelectedPath.IsEmpty();
			Tools.bShowBrowser = true;
		}
		Target.bFocusWindow = true;
		Tools.WorldEditor.BrowserSelection = Target.SelectedPath;
		CloseContentDrawer( Drawer, false );
	}

	// ステータスバーの上に重ねる。画面を分割せず、上辺のドラッグだけで高さを変える。
	void DrawContentDrawer( FContentDrawerState& Drawer, FAssetToolsState& Tools, const ImGuiViewport& View, float32 Bottom, bool bButtonHovered )
	{
		using NEditorCulture::Text;
		const auto& IO = ImGui::GetIO(); // 表示面積とポインターはメイン画面と同じ座標系で扱う。
		constexpr const char* Name = "###ContentDrawer"; // 表示言語を切り替えても配置は引き継ぐ。
		constexpr float32 Duration = 0.15f; // 下から開き切るまでの秒数。
		if ( View.Size.y <= 0 || View.Size.x <= 20 )
		{
			return;
		}
		if ( !Drawer.bHeightLoaded )
		{
			Drawer.bHeightLoaded = true;
			if ( const auto* Settings = ImGui::FindSettingsHandler( DrawerSettings ) )
			{
				Drawer.HeightRatio = *static_cast<const int32*>( Settings->UserData ) / 1000.0f;
			}
		}
		const float32 MaxHeight = NMath::Max( 1.0f, NMath::Min( View.Size.y * 0.90f, Bottom - View.Pos.y ) ); // 小さな画面でも上辺をつかめる範囲。
		const float32 MinHeight = NMath::Min( MaxHeight, ImGui::GetFrameHeightWithSpacing() * 6.0f ); // 操作列と検索が残る最小の高さ。
		const float32 Height = NMath::Clamp( View.Size.y * Drawer.HeightRatio, MinHeight, MaxHeight ); // 画面を縮めたときも保存値は変えない。
		const bool bOpening = Drawer.Elapsed == 0.0f; // 開いたボタンの入力で同じフレームに閉じない。
		Drawer.Elapsed = NMath::Min( Duration, Drawer.Elapsed + IO.DeltaTime );
		const float32 Remaining = 1.0f - Drawer.Elapsed / Duration; // 止まる直前ほど移動量を小さくする。
		const float32 Display = Height * ( 1.0f - Remaining * Remaining ); // 一時表示がステータスバーを覆わないようにする。
		const ImVec2 Origin( View.Pos.x + 10, Bottom - Display ); // 左右に同じ余白を残す。
		const ImVec2 Size( View.Size.x - 20, Display ); // 下辺の位置は固定する。
		const bool bPopup = ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopup ); // 作成・改名・確認中はダイアログが先に入力を処理する。
		const bool bOutside = !ImGui::IsMouseHoveringRect( Origin, ImVec2( Origin.x + Size.x, Bottom ), false ); // クリックを奪わずに閉じる。
		const auto* Drag = ImGui::GetDragDropPayload(); // 外へ出た後も ImGui がコピー済みのパスをドロップ先へ渡す。
		const bool bPlacing = Drag && Drag->IsDataType( NDebugUI::WorldAssetPayloadType ); // ほかの種類のドラッグでは閉じない。
		if ( bPlacing )
		{
			Tools.bShowWorldEditor = true;
		}
		if ( !bOpening && !bPopup && bOutside && ( bPlacing || ( !bButtonHovered && ( ImGui::IsMouseClicked( ImGuiMouseButton_Left ) || ImGui::IsMouseClicked( ImGuiMouseButton_Right ) ) ) ) )
		{
			CloseContentDrawer( Drawer, false );
			return;
		}

		ImGui::SetNextWindowViewport( View.ID );
		ImGui::SetNextWindowPos( Origin );
		ImGui::SetNextWindowSize( Size );
		if ( bOpening )
		{
			ImGui::SetNextWindowFocus();
		}
		const ImGuiWindowFlags Flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings; // アニメーション中の座標や高さを記録しない。
		ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 8, 0 ) );
		const bool bDraw = ImGui::Begin( Name, nullptr, Flags ); // 子の一覧には通常の余白を使う。
		ImGui::PopStyleVar();
		if ( bDraw )
		{
			ImGui::InvisibleButton( "##DrawerHeight", ImVec2( ImGui::GetContentRegionAvail().x, 5.0f ) );
			if ( ImGui::IsItemHovered() || ImGui::IsItemActive() )
			{
				ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeNS );
				ImGui::GetWindowDrawList()->AddRectFilled( ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::GetColorU32( ImGuiCol_SeparatorHovered ) );
			}
			if ( ImGui::IsItemActivated() )
			{
				Drawer.ResizeStart = Height;
			}
			if ( ImGui::IsItemActive() )
			{
				Drawer.HeightRatio = NMath::Clamp( Drawer.ResizeStart - ImGui::GetMouseDragDelta( ImGuiMouseButton_Left, 0 ).y, MinHeight, MaxHeight ) / View.Size.y;
				if ( auto* Settings = ImGui::FindSettingsHandler( DrawerSettings ) )
				{
					*static_cast<int32*>( Settings->UserData ) = static_cast<int32>( Drawer.HeightRatio * 1000.0f + 0.5f );
					ImGui::MarkIniSettingsDirty();
				}
			}
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted( Text( "コンテンツドロワー", "Content Drawer" ) );
			const char* Label = Text( "レイアウトにドッキング", "Dock in Layout" ); // 狭い画面でもボタンを押せる幅を確保する。
			const float32 ButtonWidth = NMath::Max( 128.0f, ImGui::CalcTextSize( Label ).x + 18.0f ); // 既存のメニューと同じ文字倍率。
			if ( Size.x > ButtonWidth + ImGui::GetItemRectSize().x + 28 )
			{
				ImGui::SameLine( Size.x - ButtonWidth - 8 );
			}
			if ( ImGui::Button( Label, ImVec2( ButtonWidth, 0 ) ) )
			{
				DockContentDrawer( Tools, Drawer );
			}
			if ( Drawer.bOpen )
			{
				ImGui::Separator();
				const auto Open = [&]( const FString& Path )
				{
					if ( !NDebugUI::OpenAssetInEditor( Tools, Path ) )
					{
						return false;
					}
					CloseContentDrawer( Drawer, false );
					return true;
				};
				NDebugUI::DrawAssetBrowserContents( Drawer.Browser, Open, [&]( const FString& Path ) { return NDebugUI::IsAssetOpenInEditor( Tools, Path ); } );
				if ( Drawer.Browser.bActiveView )
				{
					Tools.WorldEditor.BrowserSelection = Drawer.Browser.SelectedPath;
				}
				if ( !bOpening && !bButtonHovered && !Drawer.Browser.bActiveView && !bPopup && !Drag && !ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopup ) )
				{
					CloseContentDrawer( Drawer, false );
				}
			}
		}
		ImGui::End();
	}

	// プレイとシミュレーションの共通操作。起動と再開、視点の切り替えは同時に行わない。
	void DrawPlayControls( FAssetToolsState& Tools, CEditorPlaySession& Play )
	{
		using EMode = CEditorPlaySession::EMode;
		using NEditorCulture::Text;
		const auto& World = Tools.WorldEditor; // 再生元の編集状態を確認する。
		const bool bRunning = Play.IsRunning(); // 起動中も二重に開始できない。
		const bool bStopping = Play.IsStopping(); // ゲームが終了するまで次の起動を待つ。
		const bool bCanStop = bRunning && !bStopping; // 起動中のキャンセルにも使う。
		const bool bReady = bCanStop && Play.IsReady(); // ゲームが入力を受け取れる期間。
		const bool bPaused = bReady && Play.IsPaused(); // 一時停止中だけコマ送りできる。
		const bool bCanStart = !bRunning && !bStopping && Tools.bShowWorldEditor && !World.Session.IsGizmoDragging(); // 変形途中の状態を複製しない。
		const bool bViewport = bReady && Play.IsViewport(); // 別窓での再生には自由カメラを接続しない。
		const bool bObserver = bViewport && Play.IsObserver(); // 一時停止してもプレイヤーとの切り替えを保つ。
		const bool bUseKeys = CanUsePlayKeys( World, bViewport ); // ツールバーを描く前の入力先を使う。
		const bool bCanEmbed = !bRunning && Play.CanEmbed(); // 非対応の描画方式では別窓だけを提供する。
		EMode Mode = bCanEmbed && Play.GetMode() != EMode::NewWindow ? EMode::Viewport : EMode::NewWindow; // UE と同じくシミュレート後の再生はビューポートで始める。

		ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( ImGuiCol_FrameBg ) );
		ImGui::BeginDisabled( !bCanStart && !bReady );
		const char* StartHint = Mode == EMode::Viewport ? Text( "選択ビューポートでプレイ   Alt+P", "Play in Selected Viewport   Alt+P" ) : Text( "新しいウィンドウでプレイ   Alt+P", "Play in New Window   Alt+P" ); // 次に使う再生先。
		const char* Hint = bPaused ? Text( "再開   Pause", "Resume   Pause" ) : Text( "一時停止   Pause", "Pause Game   Pause" ); // 先頭のボタンは状態に合わせて役割が変わる。
		const EToolIcon StartIcon = Mode == EMode::Viewport ? EToolIcon::Play : EToolIcon::PlayWindow; // 選択中の表示先を記号で区別する。
		const bool bPrimary = ToolButton( bRunning ? ( bPaused ? EToolIcon::Play : EToolIcon::Pause ) : StartIcon, bRunning ? Hint : StartHint ); // 開始、一時停止、再開。
		ImGui::EndDisabled();
		ImGui::SameLine( 0, 1 );
		ImGui::BeginDisabled( !bPaused );
		const bool bStep = ToolButton( EToolIcon::Step, Text( "1 フレーム進める", "Advance One Frame" ) ); // 進めた後も停止を維持する。
		ImGui::EndDisabled();
		ImGui::SameLine( 0, 1 );
		ImGui::BeginDisabled( !bCanStop );
		const bool bStop = ToolButton( EToolIcon::Stop, bCanStop && !bReady ? Text( "起動をキャンセル   Esc", "Cancel Launch   Esc" ) : Text( "停止   Esc", "Stop   Esc" ) ); // 編集パネルを閉じても停止できる。
		ImGui::EndDisabled();
		bool bSwitch = false; // 再生中は視点だけを切り替える。
		bool bSimulate = false; // 停止中は自由カメラで起動する。
		if ( bViewport )
		{
			ImGui::SameLine( 0, 1 );
			bSwitch = bObserver ? ToolButton( EToolIcon::Possess, Text( "プレイヤーを操作   F8", "Possess   F8" ) ) : ToolButton( EToolIcon::Eject, Text( "プレイヤーから離れる   F8", "Eject   F8" ) );
		}
		else if ( bCanEmbed )
		{
			ImGui::SameLine( 0, 1 );
			ImGui::BeginDisabled( !bCanStart );
			bSimulate = ToolButton( EToolIcon::Simulate, Text( "シミュレート   Alt+S", "Simulate   Alt+S" ) );
			ImGui::EndDisabled();
		}
		const bool bSelected = DrawPlayMenu( Mode, bCanEmbed, bCanStart ); // メニュー項目を押した場合はその方式を使う。
		ImGui::PushID( "##PlayCapture" );
		if ( bReady )
		{
			ImGui::SameLine( 0, 6 );
			ImGui::BeginDisabled( Play.IsCapturing() );
			const char* Label = Play.IsCapturing() ? Text( "保存中…", "Saving…" ) : Text( "配置を保存", "Save Layout" ); // 通常の上書き保存と区別する。
			if ( ToolButton( EToolIcon::Save, Text( "プレイ中の配置を新しいワールドに保存", "Save play state as a new world" ), Label ) )
			{
				Play.Capture();
			}
			ImGui::EndDisabled();
		}
		if ( const auto& Path = Play.GetLastCapturePath(); !Path.IsEmpty() )
		{
			ImGui::SameLine( 0, 1 );
			if ( ToolButton( EToolIcon::Folder, *Path, Text( "保存先", "Locate" ) ) )
			{
				// 変更中の文書をそのままにして、保存先だけを一覧で選択する。
				if ( !NDebugUI::RevealAsset( Tools.Browser, Path ) )
				{
					Tools.Browser.StatusMessage = FString( Text( "見つかりません  ", "Not found  " ) ) + Path;
					Tools.Browser.bStatusIsError = true;
				}
				Tools.bShowBrowser = true;
				if ( ImGui::FindWindowByName( "###Project" ) )
				{
					ImGui::SetWindowCollapsed( "###Project", false );
					ImGui::SetWindowFocus( "###Project" );
				}
			}
		}
		else if ( !Play.GetCaptureError().IsEmpty() )
		{
			ImGui::SameLine( 0, 6 );
			ImGui::TextColored( ImVec4( 1.0f, 0.5f, 0.4f, 1.0f ), "%s", Text( "保存失敗", "Save failed" ) );
			ImGui::SetItemTooltip( "%s", *Play.GetCaptureError() );
		}
		ImGui::PopID();
		ImGui::PopStyleColor();
		if ( bStopping || ( bRunning && !bReady ) )
		{
			ImGui::SameLine( 0, 8 );
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled( "%s", bStopping ? Text( "停止中…", "Stopping…" ) : Text( "起動中…", "Starting…" ) );
		}

		if ( bCanStop && ( bStop || ( bUseKeys && ConsumeShortcut( ImGuiKey_Escape ) ) ) )
		{
			Play.Stop();
		}
		else if ( bPaused && bStep )
		{
			Play.Step();
		}
		else if ( bReady && ( bPrimary || ( bUseKeys && ConsumeShortcut( ImGuiKey_Pause ) ) ) )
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
		else if ( bViewport && ( bSwitch || ( bUseKeys && ( ConsumeShortcut( ImGuiKey_F8 ) || ( !bObserver && ConsumeShortcut( ImGuiKey_S, ImGuiMod_Alt ) ) ) ) ) )
		{
			Play.ToggleObserver();
		}
		else if ( bViewport && bUseKeys && ConsumeShortcut( ImGuiKey_F1, ImGuiMod_Shift ) )
		{
			Play.ReleaseInput();
		}
		else if ( bCanStart )
		{
			const bool bStartSimulation = bCanEmbed && ( bSimulate || ( bUseKeys && ConsumeShortcut( ImGuiKey_S, ImGuiMod_Alt ) ) ); // 起動直後から自由カメラにする。
			if ( bSelected || bStartSimulation || bPrimary || ( bUseKeys && ConsumeShortcut( ImGuiKey_P, ImGuiMod_Alt ) ) )
			{
				Play.SetMode( bStartSimulation ? EMode::Simulate : Mode );
				Play.Start( Tools.WorldEditor );
			}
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
	RegisterDrawerSettings();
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

bool NEditorWorkspace::Draw( FAssetToolsState& Tools, bool bReset, FConsoleWindowState& Console, bool& bShowLog, CEditorLiveCoding& LiveCoding, CEditorPlaySession& Play, FContentDrawerState* Drawer )
{
	bool bToggleConsole = false; // 常に既存のコンソールと同じ履歴と入力欄を使う。
	auto* View = ImGui::GetMainViewport(); // メニュー、操作欄、編集領域を同じ画面で分ける。
	const auto& IO = ImGui::GetIO(); // 文字入力中にショートカットを奪わない。
	const auto* Previous = ImGui::GetCurrentContext()->NavWindow; // ボタンの押下で入力先が移る前に保存する。
	if ( Drawer && !Drawer->bOpen && Previous && Previous->ID != ImHashStr( "##EditorStatus" ) && Previous->RootWindow->ID != ImHashStr( "###ContentDrawer" ) )
	{
		// ステータスバーのボタンは押すとフォーカスが移り、離すと開く。押す前の作業先を識別子で保持する。
		Drawer->ReturnWindow = Previous->ID;
	}
	const bool bPopup = ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopup ); // モーダルとメニューを先に処理する。
	const bool bShortcut = ImGui::Shortcut( ImGuiMod_Ctrl | ImGuiKey_Space, ImGuiInputFlags_RouteGlobal ); // ブラウザー内の検索中も同じキーで閉じられる。
	bool bToggleDrawer = Drawer && bShortcut && !Play.HasInput() && !bPopup && !ImGui::GetDragDropPayload() && ( Drawer->bOpen || !IO.WantTextInput ); // ステータスバーからの操作も後でまとめる。
	bool bButtonHovered = false; // 閉じるボタン自身のクリックは外側クリックと区別する。
	float32 Bottom = View->Pos.y + View->Size.y; // ステータスバーが描けない場合の下端。
	if ( Drawer && Drawer->bOpen && ( bReset || Play.HasInput() || ( !bPopup && !ImGui::GetDragDropPayload() && ConsumeShortcut( ImGuiKey_Escape ) ) ) )
	{
		CloseContentDrawer( *Drawer, !bReset && !Play.HasInput() );
	}
	const ImGuiWindowFlags Flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoDocking; // 操作欄を画面下に固定する。
	using NEditorCulture::Text;
	ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 6, 2 ) );
	DrawMainToolbar( Tools, View, Flags, Play );
	if ( ImGui::BeginViewportSideBar( "##EditorStatus", View, ImGuiDir_Down, ImGui::GetFrameHeight() + 8, Flags ) )
	{
		ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0, 0, 0, 0 ) );
		Bottom = ImGui::GetWindowPos().y;
		if ( ToolButton( EToolIcon::Folder, "Ctrl+Space", Text( "コンテンツドロワー", "Content Drawer" ) ) )
		{
			if ( Drawer )
			{
				bToggleDrawer = !Play.HasInput();
			}
			else
			{
				ToggleContent( Tools );
			}
		}
		bButtonHovered = ImGui::IsItemHovered();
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
	if ( Drawer && bToggleDrawer )
	{
		if ( Drawer->bOpen )
		{
			CloseContentDrawer( *Drawer, true );
		}
		else
		{
			Drawer->bOpen = true;
			Drawer->Elapsed = 0;
			Drawer->Browser.bFocusSearch = true;
			if ( Drawer->Browser.ViewMode < 0 )
			{
				Drawer->Browser.ViewMode = 1;
			}
		}
	}
	if ( Drawer && Drawer->bOpen )
	{
		DrawContentDrawer( *Drawer, Tools, *View, Bottom, bButtonHovered );
	}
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
