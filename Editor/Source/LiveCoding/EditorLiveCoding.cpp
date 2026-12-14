// SPDX-License-Identifier: MIT
#include "EditorLiveCoding.h"

#include "Library/Core/File/File.h"
#include "Library/Platform/System/ProjectPaths.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/DebugUI/World/WorldEditor.h"
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/Framework/World/Definition/WorldEdit.h"
#include "Library/Json/JsonObject.h"
#include "Library/Math/MathUtils.h"
#include "Library/Platform/System/FileSystem.h"
#include "Library/Platform/System/LiveModule.h"
#include "VendorModules/ImGui/imgui.h"

namespace
{
	constexpr const char* PreferencesFile = "LiveCodingPreferences.json"; // 配布するゲーム設定から分離する。
	constexpr int64 MaxLogBytes = 128 * 1024; // 診断が多い場合も画面では直近 128 KiB だけ扱う。
}

void CEditorLiveCoding::Initialize( const FString& ProjectRoot )
{
	ProjectDirectory = NFileSystem::GetFullPath( ProjectRoot );
	const FString Path = FProjectPaths( ProjectDirectory ).GetSavedDirectory() / "Editor" / PreferencesFile; // 設定していない場合は起動時に作らない。
	NJson::CJsonObject Preferences; // 設定ファイルはコンパイルやモジュールの実行を指示できない。
	if ( NFileSystem::FileExists( Path ) && Preferences.LoadFromFile( Path ) )
	{
		bEnabled = Preferences.GetValue<bool>( "Enabled", true );
		const int32 Mode = Preferences.GetValue<int32>( "Startup", static_cast<int32>( Startup ) ); // 既知の選択肢だけ復元する。
		if ( Mode >= 0 && Mode <= static_cast<int32>( EStartup::Manual ) )
		{
			Startup = static_cast<EStartup>( Mode );
		}
	}
	bSessionActive = bEnabled && Startup != EStartup::Manual;
	bShowConsole = bEnabled && Startup == EStartup::Automatic;
}

void CEditorLiveCoding::SavePreferences()
{
	bSaveFailed = true;
	const FString SettingsDirectory = FProjectPaths( ProjectDirectory ).GetSavedDirectory() / "Editor"; // 操作設定は中間ファイルを消しても残す。
	if ( !NFileSystem::EnsureDirectory( SettingsDirectory ) )
	{
		return;
	}
	const FString Path = SettingsDirectory / PreferencesFile; // このゲーム専用の操作設定。
	const FString Temporary = FProjectPaths::CreatePendingFile( Path ); // 書き込み失敗時に前の設定を壊さない。
	if ( Temporary.IsEmpty() )
	{
		return;
	}
	NJson::CJsonObject Preferences; // 実行中の世代やログは保存しない。
	Preferences.Set( "Enabled", bEnabled );
	Preferences.Set( "Startup", static_cast<int32>( Startup ) );
	bSaveFailed = !Preferences.SaveToFile( Temporary ) || !NFileSystem::OverwriteFile( Temporary, Path );
	if ( bSaveFailed )
	{
		NFileSystem::RemoveFile( Temporary );
	}
}

void CEditorLiveCoding::SetEnabled( bool bValue )
{
	if ( IsBuilding() || bEnabled == bValue )
	{
		return;
	}
	bEnabled = bValue;
	if ( !bEnabled )
	{
		Shutdown();
	}
	else
	{
		bSessionActive = true;
	}
	SavePreferences();
}

bool CEditorLiveCoding::Compile( const FString& ProjectRoot, const FString& PlayKey )
{
	if ( !CanCompile() )
	{
		return false;
	}
	bSessionActive = true;
	bShowConsole = true;
	LogSize = -1;
	LogDelay = 0.0f;
	LogText.Empty();
	GameRequest = NLiveModule::OpenGameSession( PlayKey.IsEmpty() ? ProjectRoot : PlayKey, false, &bGameBuild );
	// 再生中のゲームが応答しない場合に、別のゲームやエディターのコードを変更しない。
	bGameBuild |= !PlayKey.IsEmpty();
	GameLog.Empty();
	GameResult = 0;
	GameWait = 0.0f;
	if ( bGameBuild )
	{
		if ( !GameRequest )
		{
			GameResult = -1;
			NoticeSeconds = 7.0f;
			return false;
		}
		return true;
	}
	const bool bStarted = Host.Compile( ProjectRoot ); // ソースがなければ即座に失敗を伝える。
	NoticeSeconds = bStarted ? 0.0f : 7.0f;
	return bStarted;
}

FString CEditorLiveCoding::GetStatus() const
{
	using NEditorCulture::Text;
	if ( IsBuilding() )
	{
		return Text( "C++ ビルド中", "Building C++" );
	}
	if ( bGameBuild )
	{
		return GameResult > 0 ? FString::Printf( Text( "ゲームに反映   #%d", "Game updated   #%d" ), GameResult ) : Text( "ゲームへの反映に失敗", "Game update failed" );
	}
	if ( Host.HasFailed() )
	{
		return IsLoaded() ? Text( "C++ 失敗・旧版を使用中", "C++ failed, previous version active" ) : Text( "C++ ビルド失敗", "C++ build failed" );
	}
	return IsLoaded() ? FString::Printf( "C++  #%d   %s", Host.GetGeneration(), *Caption ) : FString();
}

void CEditorLiveCoding::RequestRun()
{
	bRun = IsLoaded() && !IsBuilding();
}

void CEditorLiveCoding::Tick( FWorldEditorState& World, float32 DeltaSeconds )
{
	NoticeSeconds = NMath::Max( 0.0f, NoticeSeconds - DeltaSeconds );
	LogDelay = NMath::Max( 0.0f, LogDelay - DeltaSeconds );
	if ( GameRequest )
	{
		GameWait += DeltaSeconds;
		int64 BuildId = 0; // 受信した番号から、このプロジェクト内のログだけを開く。
		const bool bDone = GameRequest->Poll( BuildId, GameResult ); // ゲーム側のフレーム境界で反映されるまで待つ。
		if ( BuildId > 0 && GameLog.IsEmpty() )
		{
			GameLog = FProjectPaths( ProjectDirectory ).GetIntermediateDirectory() / "LiveClasses" / FString::Printf( "%lld/Build.log", static_cast<long long>( BuildId ) );
			GameLog = NFileSystem::GetFullPath( GameLog );
		}
		if ( bDone || GameWait > 120.0f )
		{
			if ( !bDone )
			{
				GameResult = -1;
			}
			GameRequest.Reset();
			LogSize = -1;
			LogDelay = 0.0f;
			NoticeSeconds = HasFailed() ? 7.0f : 3.0f;
			NWorldEditorUI::SetStatus( World, GetStatus(), HasFailed() );
		}
		return;
	}
	if ( !IsLoaded() && !IsBuilding() )
	{
		return;
	}
	const bool bWasBuilding = IsBuilding(); // 完了時だけエディターに結果を通知する。
	auto& Session = World.Session; // ワールドや選択を DLL に所有させない。
	const int32 Id = Session.GetPrimary(); // 編集先は実行したときに選択されている物に限定する。
	const FWorldObject* Selected = Session.Document.Get().FindObject( Id ); // 何も選ばずにビルドしてもよい。
	FLiveModuleFrame Frame; // ポインターを次のフレームへ持ち越さない。
	Frame.DeltaSeconds = DeltaSeconds;
	Frame.bRun = bRun && Selected && !Session.IsMeshEditing() && !World.HiddenInEditor.Contains( Id );
	bRun = false;
	if ( Selected )
	{
		Frame.SelectedId = Id;
		Frame.Position[0] = Selected->Transform.Position.x;
		Frame.Position[1] = Selected->Transform.Position.y;
		Frame.Position[2] = Selected->Transform.Position.z;
	}
	const bool bAllowEdit = Frame.bRun; // DLL からの書き換えでは操作を許可しない。
	const bool bUpdated = Host.Tick( Frame ); // 初回ビルドに失敗した場合は更新されない。
	Frame.Status[sizeof( Frame.Status ) - 1] = 0;
	if ( Caption != Frame.Status )
	{
		Caption = Frame.Status;
	}
	if ( bWasBuilding && !IsBuilding() )
	{
		NoticeSeconds = Host.HasFailed() ? 7.0f : 3.0f;
		LogSize = -1; // 終了直前の追記も一度だけ読み直す。
		LogDelay = 0.0f;
		NWorldEditorUI::SetStatus( World, GetStatus(), Host.HasFailed() );
	}
	if ( bUpdated && bAllowEdit && Frame.bApplyPosition && NMath::IsFinite( Frame.Position[0] ) && NMath::IsFinite( Frame.Position[1] ) && NMath::IsFinite( Frame.Position[2] ) )
	{
		NWorldEdit::EditObject( Session.Document, Id )->Transform.Position = FVector3( Frame.Position[0], Frame.Position[1], Frame.Position[2] );
		NWorldEditorUI::SetStatus( World, GetStatus() );
	}
}

void CEditorLiveCoding::Shutdown()
{
	GameRequest.Reset();
	GameLog.Empty();
	bGameBuild = false;
	bRun = false;
	bCompileRequested = false;
	bSessionActive = false;
	bShowConsole = false;
	NoticeSeconds = 0.0f;
	LogText.Empty();
	LogSize = -1;
	Host.Shutdown();
	Caption.Empty();
}

void CEditorLiveCoding::DrawCompileButton()
{
	using NEditorCulture::Text;
	const float Size = ImGui::GetFrameHeight(); // ステータスバー内で左右の高さをそろえる。
	ImGui::PushID( "LiveCoding" );
	ImGui::BeginDisabled( !CanCompile() );
	if ( ImGui::Button( "##Compile", ImVec2( Size + 3.0f, Size ) ) )
	{
		bCompileRequested = true;
	}
	const ImVec2 Corner = ImGui::GetItemRectMin(); // 金づちの図形は文字の大きさに合わせる。
	const auto Point = [Corner, Size]( float X, float Y ) { return ImVec2( Corner.x + 1.5f + Size * X, Corner.y + Size * Y ); };
	auto& Draw = *ImGui::GetWindowDrawList(); // 無効時はボタンと同じ濃さにする。
	const ImU32 Ink = ImGui::GetColorU32( ImGuiCol_Text ); // 記号の色。
	Draw.AddLine( Point( 0.18f, 0.81f ), Point( 0.63f, 0.36f ), Ink, Size * 0.14f );
	Draw.AddQuadFilled( Point( 0.37f, 0.23f ), Point( 0.52f, 0.08f ), Point( 0.91f, 0.47f ), Point( 0.76f, 0.62f ), Ink );
	ImGui::EndDisabled();
	if ( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
	{
		ImGui::SetTooltip( "%s", !bEnabled ? Text( "Live Coding は無効です", "Live Coding is disabled" ) : IsBuilding() ? Text( "コンパイル中", "Compiling" ) : Text( "コンパイル   Ctrl+Alt+F11", "Compile   Ctrl+Alt+F11" ) );
	}
	ImGui::SameLine( 0.0f, 1.0f );
	if ( ImGui::ArrowButton( "##Options", ImGuiDir_Down ) )
	{
		ImGui::OpenPopup( "CompileOptions" );
	}
	ImGui::SetItemTooltip( "%s", Text( "コンパイル オプション", "Compile Options" ) );
	if ( ImGui::BeginPopup( "CompileOptions" ) )
	{
		ImGui::SeparatorText( Text( "一般", "General" ) );
		if ( ImGui::MenuItem( Text( "Live Coding を有効化", "Enable Live Coding" ), nullptr, bEnabled, !IsBuilding() ) )
		{
			SetEnabled( !bEnabled );
		}
		ImGui::SeparatorText( Text( "アクション", "Actions" ) );
		if ( ImGui::MenuItem( Text( "セッションを開始", "Start Session" ), nullptr, false, bEnabled && !bSessionActive ) )
		{
			bSessionActive = true;
			bShowConsole = true;
		}
		if ( ImGui::MenuItem( Text( "コンソールを表示", "Show Console" ), nullptr, false, bSessionActive ) )
		{
			bShowConsole = true;
			ImGui::SetWindowFocus( "###LiveCodingConsole" );
		}
		if ( ImGui::MenuItem( Text( "設定...", "Settings..." ) ) )
		{
			bShowPreferences = true;
			ImGui::SetWindowFocus( "###LiveCodingPreferences" );
		}
		ImGui::EndPopup();
	}
	ImGui::PopID();
}

void CEditorLiveCoding::DrawPreferences()
{
	using NEditorCulture::Text;
	ImGui::SetNextWindowSize( ImVec2( 460.0f, 185.0f ), ImGuiCond_FirstUseEver );
	if ( ImGui::Begin( Text( "エディター環境設定###LiveCodingPreferences", "Editor Preferences###LiveCodingPreferences" ), &bShowPreferences ) )
	{
		ImGui::SeparatorText( Text( "一般   /   Live Coding", "General   /   Live Coding" ) );
		bool bValue = bEnabled; // ビルド中は使用可否を変更させない。
		ImGui::BeginDisabled( IsBuilding() );
		if ( ImGui::Checkbox( Text( "Live Coding を有効化", "Enable Live Coding" ), &bValue ) )
		{
			SetEnabled( bValue );
		}
		ImGui::EndDisabled();
		ImGui::BeginDisabled( !bEnabled );
		const char* Modes[] = { Text( "自動開始してコンソールを表示", "Start automatically and show console" ), Text( "自動開始してコンソールを非表示", "Start automatically but hide console" ), Text( "手動", "Manual" ) }; // EStartup の順。
		int Mode = static_cast<int>( Startup ); // 次回起動時の動作。
		ImGui::SetNextItemWidth( -ImGui::CalcTextSize( Text( "起動時", "Startup" ) ).x - ImGui::GetStyle().ItemInnerSpacing.x );
		if ( ImGui::Combo( Text( "起動時", "Startup" ), &Mode, Modes, IM_ARRAYSIZE( Modes ) ) )
		{
			Startup = static_cast<EStartup>( Mode );
			SavePreferences();
		}
		ImGui::SetItemTooltip( "%s", Text( "次の起動時に反映", "Applies on next launch" ) );
		ImGui::EndDisabled();
		if ( bSaveFailed )
		{
			ImGui::TextColored( ImVec4( 1, 0.4f, 0.3f, 1 ), "%s", Text( "設定を保存できません", "Could not save preferences" ) );
		}
	}
	ImGui::End();
}

bool CEditorLiveCoding::RefreshLog()
{
	if ( LogDelay > 0.0f || ( !IsBuilding() && LogSize >= 0 ) )
	{
		return false;
	}
	LogDelay = 0.25f;
	const FString Path = GetLogPath(); // 今回のビルドのファイルだけを読む。
	const int64 Size = Path.IsEmpty() ? -1 : NFileSystem::GetFileSize( Path ); // 書き込み途中のサイズ。
	if ( Size <= 0 || Size == LogSize )
	{
		return false;
	}
	FFile Log; // ビルドの追記を妨げず、読み終えたらすぐ閉じる。
	const int64 Offset = NMath::Max( static_cast<int64>( 0 ), Size - MaxLogBytes ); // 先頭を省いた場合は画面にも示す。
	if ( !Log.Open( Path, FFile::EMode::Read ) || !Log.Seek( Offset ) )
	{
		return false;
	}
	TArray<char> Bytes; // 文字列内の改行をそのまま表示する。
	Bytes.AddUninitialized( static_cast<int32>( Size - Offset ) );
	if ( Log.Read( Bytes.GetData(), static_cast<usize>( Bytes.Num() ) ) != static_cast<usize>( Bytes.Num() ) )
	{
		return false;
	}
	LogSize = Size;
	constexpr uint32 ConsoleCodePage = 1; // Windows PowerShell の既定の出力は OS のコンソール用文字コード。
	FString Raw( Bytes.GetData(), Bytes.Num() ); // UTF-8 を優先し、従来のビルドツールの出力も読む。
	if ( !Raw.IsValidUtf8() )
	{
		Raw = FString::FromCodePage( Bytes.GetData(), Bytes.Num(), ConsoleCodePage );
	}
	LogText = Raw.Replace( "\r", "" );
	return true;
}

void CEditorLiveCoding::DrawConsole()
{
	using NEditorCulture::Text;
	const auto* View = ImGui::GetMainViewport(); // 初回は作業画面の中央に収まる大きさにする。
	ImGui::SetNextWindowSize( ImVec2( NMath::Min( 750.0f, View->WorkSize.x * 0.85f ), NMath::Min( 320.0f, View->WorkSize.y * 0.65f ) ), ImGuiCond_FirstUseEver );
	ImGui::SetNextWindowPos( View->GetWorkCenter(), ImGuiCond_FirstUseEver, ImVec2( 0.5f, 0.5f ) );
	if ( ImGui::Begin( Text( "Live Coding コンソール###LiveCodingConsole", "Live Coding Console###LiveCodingConsole" ), &bShowConsole, ImGuiWindowFlags_NoFocusOnAppearing ) )
	{
		ImGui::BeginDisabled( !CanCompile() );
		if ( ImGui::Button( Text( "コンパイル", "Compile" ) ) )
		{
			bCompileRequested = true;
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled( LogText.IsEmpty() );
		if ( ImGui::Button( Text( "コピー", "Copy" ) ) )
		{
			ImGui::SetClipboardText( *LogText );
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::AlignTextToFramePadding();
		const FString Status = GetStatus(); // コンパイル前はセッションだけ準備できている。
		ImGui::TextUnformatted( Status.IsEmpty() ? Text( "準備完了", "Ready" ) : *Status );
		if ( ImGui::IsItemHovered() && !GetLogPath().IsEmpty() )
		{
			ImGui::SetTooltip( "%s", *GetLogPath() );
		}
		ImGui::Separator();
		if ( ImGui::BeginChild( "##BuildLog", ImVec2( 0, 0 ), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar ) )
		{
			const bool bAtEnd = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f; // 過去の行を確認中なら表示位置を保つ。
			const bool bChanged = RefreshLog(); // 閉じたコンソールではファイルに触れない。
			if ( LogSize > MaxLogBytes )
			{
				ImGui::TextDisabled( "%s", Text( "末尾 128 KiB", "Last 128 KiB" ) );
			}
			if ( HasFailed() && GetLogPath().IsEmpty() )
			{
				ImGui::TextUnformatted( Text( "対象のゲームを起動するか、エディター用モジュールを確認してください。", "Start the game or check the editor module." ) );
			}
			ImGui::TextUnformatted( *LogText );
			if ( bChanged && bAtEnd )
			{
				ImGui::SetScrollHereY( 1.0f );
			}
		}
		ImGui::EndChild();
	}
	ImGui::End();
}

void CEditorLiveCoding::DrawNotification() const
{
	if ( !IsBuilding() && NoticeSeconds <= 0.0f )
	{
		return;
	}
	using NEditorCulture::Text;
	auto* View = ImGui::GetMainViewport(); // 通知専用ウィンドウを開かず、入力を奪わない。
	const FString Message = bGameBuild || IsBuilding() || HasFailed() ? GetStatus() : FString::Printf( Text( "コンパイル完了   #%d", "Compile complete   #%d" ), Host.GetGeneration() ); // 長いモジュールの説明は専用コンソールだけに出す。
	const ImVec2 Extent = ImGui::CalcTextSize( *Message ); // 表示言語と倍率に合わせて幅を決める。
	const ImVec2 End( View->WorkPos.x + View->WorkSize.x - 14.0f, View->WorkPos.y + View->WorkSize.y - 12.0f ); // ステータスバーの上。
	const ImVec2 Start( End.x - Extent.x - 34.0f, End.y - Extent.y - 20.0f ); // 左端に状態の色を置く。
	auto& Draw = *ImGui::GetForegroundDrawList( View ); // 背後の編集操作はそのまま受け付ける。
	const ImU32 Color = IsBuilding() ? IM_COL32( 65, 154, 239, 255 ) : HasFailed() ? IM_COL32( 237, 85, 70, 255 ) : IM_COL32( 120, 191, 80, 255 ); // 進行中、失敗、成功。
	Draw.AddRectFilled( Start, End, IM_COL32( 28, 28, 28, 248 ), 4.0f );
	Draw.AddRect( Start, End, IM_COL32( 83, 83, 83, 230 ), 4.0f );
	Draw.AddRectFilled( Start, ImVec2( Start.x + 4.0f, End.y ), Color, 3.0f );
	Draw.AddText( ImVec2( Start.x + 17.0f, Start.y + 10.0f ), IM_COL32_WHITE, *Message );
}

bool CEditorLiveCoding::DrawWindows()
{
	if ( bShowPreferences )
	{
		DrawPreferences();
	}
	if ( bShowConsole )
	{
		DrawConsole();
	}
	DrawNotification();
	const bool bCompile = bCompileRequested && CanCompile(); // 同一フレームの重複操作も一度にまとめる。
	bCompileRequested = false;
	return bCompile;
}
