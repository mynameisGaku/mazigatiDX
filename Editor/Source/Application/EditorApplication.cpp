#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "EditorApplication.h"
#include "EditorWorkspace.h"

#include "Library/Core/Interfaces/Platform/IPlatform.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Render/RenderLook.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/Console/BuiltinCommands.h"
#include "Library/Framework/DebugView/DebugViews.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Engine/GraphicsSettings.h"
#include "Library/Framework/Engine/ScreenConfig.h"
#include "Library/Framework/World/Definition/WorldDefinition.h"
#include "Library/Framework/World/Runtime/WorldProperty.h"
#include "Library/Json/JsonObject.h"
#include "Library/Math/MathUtils.h"
#include "Library/Platform/System/FileSystem.h"
#include "Library/Platform/System/LiveModule.h"
#include "Library/Framework/Scene/SceneManager.h"
#include "Library/Platform/System/CommandLine.h"
#include "Source/Scene/EditorScene.h"
#include "VendorModules/ImGui/imgui.h"

DEFINE_LOG_CATEGORY_STATIC( LogEditor, Log )

namespace
{
	// 起動と標準配置の復元で、既存のワールドや選択を変えずに表示するパネルだけをそろえる。
	void SetDefaultPanels( FAssetToolsState& Tools )
	{
		Tools.bShowWorldEditor = true;
		Tools.bShowBrowser = true;
		Tools.WorldEditor.bShowOutliner = true;
		Tools.WorldEditor.bShowInspector = true;
		Tools.WorldEditor.bShowPlacement = true;
		Tools.WorldEditor.bShowAssets = false;
		Tools.WorldEditor.bShowIssues = false;
	}

	// 以前の記録に表示用の文字列が無いときは、C++ の名前で表示する。
	FString ReadLabel( const NlohmannJson& Entry, const char* Key )
	{
		const auto Found = Entry.find( Key ); // 型が異なる説明文も省略扱いにする。
		return Found != Entry.end() && Found->is_string() ? Found->get<FString>() : FString();
	}

	// 列挙値の表示名だけを差し替えられるよう、選択肢と保存値の対応を確認する。
	bool ReadEnumValues( const NlohmannJson& Values, FWorldClassProperty& Out )
	{
		if ( !Values.is_array() || Values.empty() )
		{
			return false;
		}
		bool bHasDefault = false; // 既定値も必ず選び直せることを確認する。
		for ( const auto& Item : Values )
		{
			if ( !Item.is_object() || !Item.contains( "Value" ) || !Item["Value"].is_number_integer() )
			{
				return false;
			}
			const float64 Number = Item["Value"].get<float64>(); // 符号なしの巨大な値を小さな整数へ変換しない。
			const FString Name = ReadLabel( Item, "Name" ); // 表示名の重複は許すが、列挙子と数値は一意とする。
			if ( !NWorld::IsValidClassName( Name ) || Number < Out.Min || Number > Out.Max || Out.EnumValues.ContainsByPredicate( [&]( const auto& Other ) { return Other.Value == Number || Other.Name == Name; } ) )
			{
				return false;
			}
			const int32 Value = static_cast<int32>( Number ); // 下限と上限はすでに int32 の範囲内。
			bHasDefault |= Value == Out.Default.IntValue;
			Out.EnumValues.Add( FWorldClassProperty::FEnumValue{ Name, ReadLabel( Item, "DisplayName" ), Value } );
		}
		return bHasDefault;
	}

	// ワールドの編集欄で使える型と範囲だけを受け付ける。古い記録や壊れた項目は読み飛ばす。
	bool ReadClassProperty( const NlohmannJson& Entry, FWorldClassProperty& Out )
	{
		if ( !Entry.is_object() || !Entry.contains( "Name" ) || !Entry["Name"].is_string() || !Entry.contains( "Type" ) || !Entry.contains( "Default" ) )
		{
			return false;
		}
		const FString Name = Entry["Name"].get<FString>(); // 構造体の項目はメンバーをドットでつないだ名前。
		if ( ( Entry.contains( "ReadOnly" ) && !Entry["ReadOnly"].is_boolean() ) || ( Entry.contains( "Hidden" ) && !Entry["Hidden"].is_boolean() ) || ( Entry.contains( "EnumValues" ) && Entry["Type"] != "Int" ) )
		{
			return false;
		}
		Out.DisplayName = ReadLabel( Entry, "DisplayName" );
		Out.Category = ReadLabel( Entry, "Category" );
		Out.ToolTip = ReadLabel( Entry, "ToolTip" );
		Out.bReadOnly = Entry.contains( "ReadOnly" ) && Entry["ReadOnly"].get<bool>();
		Out.bHidden = Entry.contains( "Hidden" ) && Entry["Hidden"].get<bool>();
		Out.DeclaringStruct = ReadLabel( Entry, "DeclaringStruct" );
		Out.DeclaringClass = ReadLabel( Entry, "DeclaringClass" );
		Out.NativeType = ReadLabel( Entry, "NativeType" );
		if ( Entry.contains( "Step" ) && Entry["Step"].is_number() )
		{
			const float64 Step = Entry["Step"].get<float64>(); // 無効な指定は型ごとの既定の刻みに戻す。
			if ( Step > 0.0 && Step <= TNumericLimits<float32>::Max() )
			{
				Out.Step = static_cast<float32>( Step );
			}
		}
		const auto& Value = Entry["Default"]; // 配置時の指定を解除したときに使う初期値。
		if ( Entry["Type"] == "Asset" && Value.is_string() )
		{
			Out.AssetType = ReadLabel( Entry, "AssetType" );
			Out.Default = FWorldProp::MakeAsset( Name, Value.get<FString>() );
			return NWorldProperty::Normalize( Out.Default, EWorldPropType::Asset, 0, 0, Out.AssetType );
		}
		if ( Entry["Type"] == "Bool" && Value.is_boolean() )
		{
			Out.Default = FWorldProp::MakeBool( Name, Value.get<bool>() );
			return true;
		}
		if ( Entry["Type"] == "Vector3" && Value.is_array() && Value.size() == 3 )
		{
			for ( const auto& Axis : Value )
			{
				if ( !Axis.is_number() || !NMath::IsFinite( Axis.get<float64>() ) || NMath::Abs( Axis.get<float64>() ) > TNumericLimits<float32>::Max() )
				{
					return false;
				}
			}
			return FWorldProp::FromJsonValue( Name, Value, Out.Default );
		}
		if ( !Value.is_number() || !Entry.contains( "Min" ) || !Entry["Min"].is_number() || !Entry.contains( "Max" ) || !Entry["Max"].is_number() )
		{
			return false;
		}
		const float64 Initial = Value.get<float64>(); // 狭い型に変換する前に範囲を調べる。
		Out.Min = Entry["Min"].get<float64>();
		Out.Max = Entry["Max"].get<float64>();
		if ( !NMath::IsFinite( Initial ) || !NMath::IsFinite( Out.Min ) || !NMath::IsFinite( Out.Max ) || Initial < Out.Min || Initial > Out.Max )
		{
			return false;
		}
		if ( Entry["Type"] == "Float" && Out.Min >= -TNumericLimits<float32>::Max() && Out.Max <= TNumericLimits<float32>::Max() )
		{
			Out.Default = FWorldProp::MakeFloat( Name, Initial );
			return true;
		}
		if ( Entry["Type"] == "Int" && Value.is_number_integer() && Entry["Min"].is_number_integer() && Entry["Max"].is_number_integer() && Out.Min >= TNumericLimits<int32>::Min() && Out.Max <= TNumericLimits<int32>::Max() )
		{
			Out.Default = FWorldProp::MakeInt( Name, Value.get<int32>() );
			return !Entry.contains( "EnumValues" ) || ReadEnumValues( Entry["EnumValues"], Out );
		}
		return false;
	}
}

void CEditorApplication::OnInit()
{
	// 編集するゲームのアセットのルートフォルダー
	if ( const TOptional<FString> Root = NCommandLine::GetValue( "assets" ) )
	{
		if ( CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>() )
		{
			Assets->SetRootDirectory( Root.GetValue() );
		}
	}
	if ( CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>() )
	{
		LOG( LogEditor, Log, "Editor: asset folder '%s'", *Assets->GetRootDirectory() );
		const FString ScreenPath = Assets->GetRootDirectory() / "../Config/ScreenConfig.json"; // ゲーム側の縦横比で確認画像を作る。
		if ( NFileSystem::FileExists( ScreenPath ) )
		{
			const FScreenConfig Screen( ScreenPath ); // 異常な設定のときは既定値を維持する。
			if ( Screen.GetWidth() > 0 && Screen.GetHeight() > 0 )
			{
				Tools.WorldEditor.CameraAspect = static_cast<float32>( Screen.GetWidth() ) / static_cast<float32>( Screen.GetHeight() );
			}
		}
		LiveCoding.Initialize( Assets->GetRootDirectory() / ".." );
		Play.Initialize( Assets->GetRootDirectory() / "..", NBackendInfo::IsNull() );
	}

	// エディターだけの初期言語。ゲーム側の言語やプロジェクトの設定は変えない。
	NEditorCulture::Set( "ja" );
	if ( const auto Culture = NCommandLine::GetValue( "culture" ) )
	{
		if ( !NEditorCulture::Set( Culture.GetValue() ) )
		{
			LOG( LogEditor, Warning, "Unknown culture: %s", *Culture.GetValue() );
		}
	}
	CultureCommands = NEditorCulture::RegisterCommands( FConsoleRegistry::Global() );
	FDebugView Collision; // エディターのコンソールと表示メニューを同じ状態に結び付ける。
	Collision.Name = "Collision";
	Collision.Description = "Draw collision shapes in the viewport";
	Collision.pEnabled = &Tools.WorldEditor.bShowAllColliders;
	FDebugViewRegistry::Global().Register( Collision );
#if !COG_DEBUG_CONSOLE
	NConsole::RegisterBuiltinCommands( FConsoleRegistry::Global() );
	bShowConsole = NCommandLine::HasFlag( "console" );
	EditorConsole.bFocusInput = bShowConsole;
#endif
	RefreshWorldClasses();
	NEditorWorkspace::ApplyStyle();
	Overlay.OnDrawWindows = [this]()
	{
		Tools.WorldEditor.bCloseRequested = false;
		DrawMenuBar();
#if COG_DEBUG_CONSOLE
		auto& Console = Overlay.GetConsoleWindow(); // F3 とコマンド欄は同じ履歴を使用する。
#else
		auto& Console = EditorConsole; // Release のゲームには影響しない。
#endif
		bool bToggle = NEditorWorkspace::Draw( Tools, bResetLayout, Console, bShowOutputLog, LiveCoding, Play, &ContentDrawer ); // Debug の F3 入力は既存の表示処理が受け取る。
#if !COG_DEBUG_CONSOLE
		bToggle |= ImGui::IsKeyPressed( ImGuiKey_F3, false );
#endif
		if ( bToggle )
		{
			ToggleConsole();
		}
		bResetLayout = false;
		Tools.WorldEditor.PlayViewport = Play.IsViewport() ? &Play : nullptr;
		NDebugUI::DrawAssetTools( Tools );
		Tools.WorldEditor.PlayViewport = nullptr;
		Play.EndWorkspace( Tools.bShowWorldEditor );
		if ( LiveCoding.DrawWindows() )
		{
			CompileLiveModule();
		}
		if ( bShowOutputLog )
		{
			Overlay.DrawOutputLog( NEditorCulture::Text( "出力ログ###EditorLog", "Output Log###EditorLog" ), &bShowOutputLog );
		}
#if !COG_DEBUG_CONSOLE
		if ( bShowConsole )
		{
			NDebugUI::DrawConsoleWindow( EditorConsole, &bShowConsole );
		}
#endif
		// ほかの画面の後に描き、同じフレームの編集も未保存として数える。
		if ( IPlatform* Platform = GetAppSubsystem<IPlatform>() )
		{
			ExitConfirmation.Draw( *Platform, Tools );
		}
	};
	Overlay.Init();
	Overlay.SetDebugWindowVisible( false );
	Overlay.SetStatusLineVisible( false );

	// ツールや対象ファイルを明示した場合は、後続の引数処理で選んだ画面だけを開く。
	NDebugUI::NewWorld( Tools.WorldEditor );
	SetDefaultPanels( Tools );
	const bool bToolRequested = NCommandLine::GetValue( "tool" ).IsSet() || NCommandLine::GetValue( "ai-file" ).IsSet() || NCommandLine::GetValue( "world" ).IsSet() || NCommandLine::GetValue( "open" ).IsSet();
	Tools.WorldEditor.bExternalMenu = true;
	Tools.bShowWorldEditor = !bToolRequested;
	Tools.WorldEditor.bShowPlacement = !bToolRequested;
	Tools.bShowBrowser = !bToolRequested;
	Tools.WorldEditor.bShowNames = false;

	GetSceneManager().RegisterScene<CEditorScene>( "Editor" );
	GetSceneManager().ChangeScene( "Editor" );
}

void CEditorApplication::ToggleConsole()
{
#if COG_DEBUG_CONSOLE
	Overlay.SetConsoleVisible( !Overlay.IsConsoleVisible() );
#else
	bShowConsole = !bShowConsole;
	EditorConsole.bFocusInput = bShowConsole;
#endif
}

void CEditorApplication::CompileLiveModule()
{
	const auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // 選択中のゲーム以外から DLL を探さない。
	if ( Assets && LiveCoding.CanCompile() )
	{
		const bool bStarted = LiveCoding.Compile( Assets->GetRootDirectory() / "..", Play.GetLiveSessionKey() ); // 起動中のゲームと同じプロジェクトを指定する。
		NWorldEditorUI::SetStatus( Tools.WorldEditor, LiveCoding.GetStatus(), !bStarted );
	}
}

void CEditorApplication::RefreshWorldClasses()
{
	WorldClassDelay = 1.0f;
	const auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // --assets が指すゲームのビルドだけを参照する。
	const FString Root = Assets ? NFileSystem::GetFullPath( Assets->GetRootDirectory() / ".." ) : FString(); // ゲームのルート。
	const FString Path = CEditorPlaySession::FindGameManifest( Root ); // 対象のゲームと同じ構成の生成物だけを使う。
	Tools.WorldEditor.InitialWorldPath = Path.IsEmpty() ? FString() : Path.LeftChop( FString( ".live.json" ).Len() ) + ".initial.gxworld"; // 編集用の配置は同じゲームから取得する。
	FFileTime Time; // 前回と異なるプロジェクトなら同じ時刻でも読み直す。
	const bool bExists = !Path.IsEmpty() && NFileSystem::GetLastWriteTime( Path, Time ); // 削除された記録は候補から外す。
	const FString Stamp = bExists ? Time.ToFileNameString() : FString(); // 更新時刻の精度は秒単位。
	if ( Path == WorldClassPath && Stamp == WorldClassStamp )
	{
		return;
	}
	auto& World = Tools.WorldEditor; // 配置済みの名前は維持し、選択肢だけを更新する。
	World.ActorClasses.Reset();
	World.ScriptClasses.Reset();
	WorldClassPath = Path;
	WorldClassStamp.Empty();
	if ( !bExists )
	{
		return;
	}
	NJson::CJsonObject Manifest; // ビルド中の一時的な読み取り失敗は次回再試行する。
	if ( !Manifest.LoadFromFile( Path ) )
	{
		return;
	}
	// 同じ秒の間に続けて更新された場合に備え、次の秒に一度だけ確かめ直す。
	if ( Stamp != NFileSystem::GetCurrentLocalTime().ToFileNameString() )
	{
		WorldClassStamp = Stamp;
	}
	const auto Entries = Manifest.Get( "WorldClasses" ); // 旧形式の記録に登録一覧はない。
	if ( !Entries.is_array() )
	{
		return;
	}
	for ( const auto& Entry : Entries )
	{
		if ( !Entry.is_object() || !Entry.contains( "Name" ) || !Entry["Name"].is_string() || !Entry.contains( "Parent" ) || !Entry["Parent"].is_string() || !Entry.contains( "Kind" ) )
		{
			continue;
		}
		FWorldClassChoice Choice{ Entry["Name"].get<FString>(), Entry["Parent"].get<FString>() }; // 生成する型と継承元。
		if ( !NWorld::IsValidClassName( Choice.Name ) || !NWorld::IsValidClassName( Choice.Parent ) )
		{
			continue;
		}
		Choice.DisplayName = ReadLabel( Entry, "DisplayName" );
		Choice.ToolTip = ReadLabel( Entry, "ToolTip" );
		if ( Entry.contains( "Properties" ) && Entry["Properties"].is_array() )
		{
			for ( const auto& Field : Entry["Properties"] )
			{
				FWorldClassProperty Property; // 同じ名前で複数の編集欄を作らない。
				if ( ReadClassProperty( Field, Property ) && NWorld::IsValidClassProp( Property.Default ) && !Choice.Properties.ContainsByPredicate( [&]( const FWorldClassProperty& Existing ) { return Existing.Default.Name == Property.Default.Name; } ) )
				{
					Choice.Properties.Add( MoveTemp( Property ) );
				}
			}
		}
		NWorldEditorUI::BuildClassCategories( Choice );
		if ( Entry["Kind"] == "Actor" )
		{
			World.ActorClasses.Add( MoveTemp( Choice ) );
		}
		else if ( Entry["Kind"] == "Script" )
		{
			World.ScriptClasses.Add( MoveTemp( Choice ) );
		}
	}
}

void CEditorApplication::DrawMenuBar()
{
	if ( !ImGui::BeginMainMenuBar() )
	{
		return;
	}
	const ImVec2 Start = ImGui::GetCursorScreenPos(); // 上部バーの原点。マルチビューポートでの移動に追従する。
	const auto P = [Start]( float X, float Y ) { return ImVec2( Start.x + X, Start.y + ImGui::GetFrameHeight() * 0.5f + Y ); };
	auto* List = ImGui::GetWindowDrawList(); // エディターを識別する三面の印。
	List->AddQuadFilled( P( 4, -4 ), P( 13, -9 ), P( 22, -4 ), P( 13, 1 ), IM_COL32( 134, 206, 255, 255 ) );
	List->AddQuadFilled( P( 4, -3 ), P( 12, 2 ), P( 12, 10 ), P( 4, 5 ), IM_COL32( 38, 132, 235, 255 ) );
	List->AddQuadFilled( P( 14, 2 ), P( 22, -3 ), P( 22, 5 ), P( 14, 10 ), IM_COL32( 80, 95, 223, 255 ) );
	ImGui::Dummy( ImVec2( 21.0f, 1.0f ) );
	if ( Tools.bShowWorldEditor )
	{
		NWorldEditorUI::DrawWorldMenus( Tools.WorldEditor );
	}
	if ( ImGui::BeginMenu( NEditorCulture::Text( "ツール", "Tools" ) ) )
	{
		using NEditorCulture::Text;
		if ( ImGui::MenuItem( Text( "C++ をコンパイルして反映", "Compile and reload C++" ), "Ctrl+Alt+F11", false, LiveCoding.CanCompile() ) )
		{
			CompileLiveModule();
		}
		ImGui::SetItemTooltip( "%s", Text( "起動中のゲーム、またはエディター用の C++ をコンパイル", "Compile C++ for the running game or editor" ) );
		const int32 Id = Tools.WorldEditor.Session.GetPrimary(); // 非表示、編集中、未選択の物には実行しない。
		const bool bCanRun = LiveCoding.IsLoaded() && !LiveCoding.IsBuilding() && Id != WorldNoId && !Tools.WorldEditor.HiddenInEditor.Contains( Id ) && !Tools.WorldEditor.Session.IsMeshEditing(); // 選択を有効な状態で渡す。
		if ( ImGui::MenuItem( Text( "選択に C++ を実行", "Run C++ on selection" ), nullptr, false, bCanRun ) )
		{
			LiveCoding.RequestRun();
		}
		if ( ImGui::MenuItem( Text( "C++ をアンロード", "Unload C++" ), nullptr, false, LiveCoding.IsLoaded() && !LiveCoding.IsBuilding() ) )
		{
			LiveCoding.Shutdown();
		}
		ImGui::Separator();
		NDebugUI::DrawAssetToolsMenuItems( Tools );
		ImGui::EndMenu();
	}
	if ( ImGui::BeginMenu( NEditorCulture::Text( "ウィンドウ", "Window" ) ) )
	{
		const bool bPlacementVisible = Tools.bShowWorldEditor && Tools.WorldEditor.bShowPlacement; // ワールドを閉じた場合もメニューから開き直せる。
		if ( ImGui::MenuItem( NEditorCulture::Text( "アクターを配置", "Place Actors" ), nullptr, bPlacementVisible ) )
		{
			Tools.bShowWorldEditor = true;
			Tools.WorldEditor.bShowPlacement = !bPlacementVisible;
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "コンソール", "Console" ), "F3" ) )
		{
			ToggleConsole();
		}
		if ( ImGui::BeginMenu( NEditorCulture::Text( "言語", "Language" ) ) )
		{
			const bool bJapanese = FString( NEditorCulture::Get() ) == "ja"; // 両言語で同じ言語名を表示する。
			if ( ImGui::MenuItem( "日本語", nullptr, bJapanese ) )
			{
				NEditorCulture::Set( "ja" );
			}
			if ( ImGui::MenuItem( "English", nullptr, !bJapanese ) )
			{
				NEditorCulture::Set( "en" );
			}
			ImGui::EndMenu();
		}
		ImGui::Separator();
		if ( ImGui::BeginMenu( NEditorCulture::Text( "文字サイズ", "Text size" ) ) )
		{
			for ( int32 Percent : { 75, 85, 90, 100, 110, 125 } )
			{
				const float32 Scale = static_cast<float32>( Percent ) / 100.0f; // OS 側の倍率に対する比率。
				if ( ImGui::MenuItem( *FString::Printf( "%d%%", Percent ), nullptr, ImGui::GetStyle().FontScaleMain == Scale ) )
				{
					ImGui::GetStyle().FontScaleMain = Scale;
				}
			}
			ImGui::EndMenu();
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "標準配置に戻す", "Restore default layout" ) ) )
		{
			bResetLayout = true;
			SetDefaultPanels( Tools );
		}
		ImGui::EndMenu();
	}
	DrawGraphicsMenu();
	if ( ImGui::GetIO().KeyCtrl && ImGui::GetIO().KeyAlt && ImGui::IsKeyPressed( ImGuiKey_F11, false ) && !ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel ) )
	{
		CompileLiveModule();
	}
	if ( CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>() )
	{
		const FString Path = Assets->GetRootDirectory(); // 上部にはプロジェクト名だけを表示し、詳細はホバーで示す。
		const FString Normalized = Path.Replace( "\\", "/" ); // フォルダー名の区切りをそろえる。
		const FString Parent = Normalized.Left( Normalized.FindLast( "/" ) ); // Assets を含むフォルダー。
		const FString Project = Parent.Mid( Parent.FindLast( "/" ) + 1 ); // 末尾のプロジェクト名。
		const char* Name = Project.IsEmpty() ? "mazigatiDX" : *Project; // 右端に現在のプロジェクトを表示する。
		const float X = ImGui::GetWindowWidth() - ImGui::CalcTextSize( Name ).x - 16.0f; // メニューを隠さない。
		if ( X > ImGui::GetCursorPosX() )
		{
			ImGui::SetCursorPosX( X );
		}
		ImGui::TextDisabled( "%s", Name );
		if ( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "%s", *Path );
		}
	}
	ImGui::EndMainMenuBar();
}

void CEditorApplication::DrawGraphicsMenu()
{
	using NEditorCulture::Text;
	if ( !ImGui::BeginMenu( Text( "プロジェクト", "Project" ) ) )
	{
		GraphicsConfigPath = FString();
		return;
	}

	if ( GraphicsConfigPath.IsEmpty() )
	{
		ProjectGraphicsAPI.Empty();
		ProjectRenderLook.Empty();
		bSaveFailed = false;
		if ( const auto* Assets = GetAppSubsystem<CAssetSubsystem>() )
		{
			const FString Root = Assets->GetRootDirectory(); // --assets で選んだゲームのフォルダーだけを基準にする。
			GraphicsConfigPath = NFileSystem::GetFullPath( Root / "../Config/ScreenConfig.json" );
			NJson::CJsonObject Config; // 同じファイルから二つの項目を一度に読む。
			if ( NFileSystem::DirectoryExists( Root ) && NFileSystem::FileExists( GraphicsConfigPath ) && Config.LoadFromFile( GraphicsConfigPath ) )
			{
				ProjectGraphicsAPI = NGraphicsSettings::Read( Config );
				ProjectRenderLook = NGraphicsSettings::ReadLook( Config );
			}
		}
	}

	// 設定ごとの保存が成功したときだけチェックを移す。起動中のエディターには反映しない。
	const auto DrawChoice = [this]( FString& Current, const FString& Name, auto Save, const char* Label = nullptr )
	{
		const bool bSelected = Current.Equals( Name, ESearchCase::IgnoreCase ); // ファイルの表記ゆれも選択済みとして扱う。
		if ( ImGui::MenuItem( Label ? Label : *Name, nullptr, bSelected ) && !bSelected )
		{
			bSaveFailed = !Save( GraphicsConfigPath, Name );
			if ( !bSaveFailed )
			{
				Current = Name;
			}
		}
	};
	ImGui::TextDisabled( Text( "描画 API   /   次回起動時", "Graphics API   /   Next launch" ) );
	ImGui::SetItemTooltip( "%s", *GraphicsConfigPath );
	ImGui::Separator();
	ImGui::PushItemFlag( ImGuiItemFlags_AutoClosePopups, false ); // そのまま両方選べて、保存の失敗も確認できる。
	if ( ProjectGraphicsAPI.IsEmpty() )
	{
		ImGui::TextDisabled( Text( "設定を開けません", "Settings unavailable" ) );
	}
	else
	{
		DrawChoice( ProjectGraphicsAPI, "Auto", NGraphicsSettings::Save );
		for ( const auto Backend : NBackendInfo::GetAvailable() )
		{
			// 画面を開かない検査用の Null は起動引数やファイルで明示する。
			if ( Backend != EPlatformBackend::Null )
			{
				DrawChoice( ProjectGraphicsAPI, NBackendInfo::GetName( Backend ), NGraphicsSettings::Save );
			}
		}
	}
	if ( !ProjectGraphicsAPI.IsEmpty() || !ProjectRenderLook.IsEmpty() )
	{
		ImGui::Separator();
		ImGui::TextDisabled( Text( "DX12 の見た目   /   次回起動時", "DX12 Look   /   Next launch" ) );
		ImGui::Separator();
		if ( ProjectRenderLook.IsEmpty() )
		{
			ImGui::TextDisabled( Text( "Rendering.Look が不正です", "Invalid Rendering.Look" ) );
		}
		else
		{
			DrawChoice( ProjectRenderLook, NRenderLook::ToString( ERenderLook::Compat ), NGraphicsSettings::SaveLook, Text( "互換（Compat）", "Compat" ) );
			DrawChoice( ProjectRenderLook, NRenderLook::ToString( ERenderLook::Standard ), NGraphicsSettings::SaveLook, Text( "標準（Standard）", "Standard" ) );
			ImGui::SetItemTooltip( "%s", Text( "ブルームに対応", "Supports bloom" ) );
		}
	}
	ImGui::PopItemFlag();
	if ( bSaveFailed )
	{
		ImGui::TextUnformatted( Text( "保存できません", "Save failed" ) );
	}
	ImGui::EndMenu();
}

void CEditorApplication::OnTick( float32 DeltaTime )
{
	const bool bShortcutDown = NLiveModule::IsIDECompileShortcutDown(); // IDE で押された組み合わせも同じ操作に集める。
	if ( bShortcutDown && !bIDEShortcutDown && LiveCoding.IsSessionActive() )
	{
		CompileLiveModule();
	}
	bIDEShortcutDown = bShortcutDown;
	WorldClassDelay -= DeltaTime;
	if ( WorldClassDelay <= 0.0f )
	{
		RefreshWorldClasses();
	}
	Play.Tick( Tools.WorldEditor );
	LiveCoding.Tick( Tools.WorldEditor, DeltaTime );
	Overlay.Tick();
}

void CEditorApplication::OnDraw()
{
	Overlay.Draw( *this );
}

void CEditorApplication::OnTerm()
{
	if ( IPlatform* Platform = GetAppSubsystem<IPlatform>() )
	{
		Platform->SetCloseConfirmationEnabled( false );
	}
	Play.Stop();
	FDebugViewRegistry::Global().Unregister( "Collision" );
	LiveCoding.Shutdown();
	NDebugUI::ShutdownAssetTools( Tools );
	Overlay.Term();
	CultureCommands.Reset();
	NEditorCulture::Set( "en" );
}
