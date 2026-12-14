// SPDX-License-Identifier: MIT
#include "EditorPlaySession.h"

#include "Library/Core/File/File.h"
#include "Library/Core/Interfaces/Render/ISharedViewport.h"
#include "Library/Core/Interfaces/Input/IInput.h"
#include "Library/Framework/Engine/BackendInfo.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Math/MathUtils.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/Framework/World/Runtime/WorldPlaySnapshot.h"
#include "Library/Platform/System/FileSystem.h"

namespace
{
	// メインウィンドウの外にドッキングしたときは、その画面を所有する ImGui の入力からキーを読む。
	bool IsPanelKeyDown( EKey Key )
	{
		const auto InRange = [&]( EKey First, ImGuiKey Base ) { return ImGui::IsKeyDown( static_cast<ImGuiKey>( Base + static_cast<int32>( Key ) - static_cast<int32>( First ) ) ); }; // 続き番号になっている範囲。
		if ( Key >= EKey::A && Key <= EKey::Z )
		{
			return InRange( EKey::A, ImGuiKey_A );
		}
		if ( Key >= EKey::Num0 && Key <= EKey::Num9 )
		{
			return InRange( EKey::Num0, ImGuiKey_0 );
		}
		if ( Key >= EKey::Numpad0 && Key <= EKey::Numpad9 )
		{
			return InRange( EKey::Numpad0, ImGuiKey_Keypad0 );
		}
		if ( Key >= EKey::F1 && Key <= EKey::F12 )
		{
			return InRange( EKey::F1, ImGuiKey_F1 );
		}
		switch ( Key )
		{
		case EKey::Up: return ImGui::IsKeyDown( ImGuiKey_UpArrow );
		case EKey::Down: return ImGui::IsKeyDown( ImGuiKey_DownArrow );
		case EKey::Left: return ImGui::IsKeyDown( ImGuiKey_LeftArrow );
		case EKey::Right: return ImGui::IsKeyDown( ImGuiKey_RightArrow );
		case EKey::LeftShift: return ImGui::IsKeyDown( ImGuiKey_LeftShift );
		case EKey::RightShift: return ImGui::IsKeyDown( ImGuiKey_RightShift );
		case EKey::LeftControl: return ImGui::IsKeyDown( ImGuiKey_LeftCtrl );
		case EKey::RightControl: return ImGui::IsKeyDown( ImGuiKey_RightCtrl );
		case EKey::LeftAlt: return ImGui::IsKeyDown( ImGuiKey_LeftAlt );
		case EKey::RightAlt: return ImGui::IsKeyDown( ImGuiKey_RightAlt );
		case EKey::Space: return ImGui::IsKeyDown( ImGuiKey_Space );
		case EKey::Enter: return ImGui::IsKeyDown( ImGuiKey_Enter );
		case EKey::BackSpace: return ImGui::IsKeyDown( ImGuiKey_Backspace );
		case EKey::Tab: return ImGui::IsKeyDown( ImGuiKey_Tab );
		case EKey::Delete: return ImGui::IsKeyDown( ImGuiKey_Delete );
		case EKey::Home: return ImGui::IsKeyDown( ImGuiKey_Home );
		case EKey::End: return ImGui::IsKeyDown( ImGuiKey_End );
		case EKey::PageUp: return ImGui::IsKeyDown( ImGuiKey_PageUp );
		case EKey::PageDown: return ImGui::IsKeyDown( ImGuiKey_PageDown );
		default: return false;
		}
	}

	// ゲームのビルドが出力する形式番号だけを信頼し、他のツールや古い実行ファイルを起動しない。
	FString FindGame( const FString& Root, FString& Error )
	{
		using NEditorCulture::Text;
#if defined( _DEBUG )
		const FString Directory = Root / "Intermediate/Binaries/x64/Debug"; // デバッグ用のゲームと C++ のビルドを一致させる。
#else
		const FString Directory = Root / "Intermediate/Binaries/x64/Release"; // リリース用のゲームだけを探す。
#endif
		FString Found; // 複数あるときは無関係な実行ファイルを選ばない。
		if ( !Root.IsEmpty() && NFileSystem::DirectoryExists( Root / "Assets" ) )
		{
			for ( const FString& Name : NFileSystem::ListFiles( Directory, "*.play" ) )
			{
				const FString Marker = Directory / Name; // 実行ファイル名は同じフォルダーの同名に限る。
				const FString Exe = Marker.LeftChop( 5 ) + ".exe"; // 形式番号ファイルの中からパスは読み込まない。
				TArray<uint8> Bytes; // ビルドが書いた短い形式番号。
				if ( !Name.EndsWith( ".play" ) || !NFileSystem::FileExists( Exe ) || NFileSystem::GetFileSize( Marker ) > 16 || !NFile::ReadAllBytes( Marker, Bytes ) || Bytes.IsEmpty() || FString( reinterpret_cast<const char*>( Bytes.GetData() ), Bytes.Num() ).TrimStartAndEnd() != "3" )
				{
					continue;
				}
				if ( !Found.IsEmpty() )
				{
					Error = Text( "再生できるゲームが複数あります", "Multiple game builds found" );
					return {};
				}
				Found = Exe;
			}
		}
		if ( Found.IsEmpty() )
		{
			Error = FString::Printf( Text( "ゲームをビルドしてください   %s", "Build the game first   %s" ), *Directory );
		}
		return Found;
	}
}

FString CEditorPlaySession::FindGameManifest( const FString& ProjectRoot )
{
	FString Error; // ゲームの未ビルドは、再生を要求したときにだけ通知する。
	const FString Exe = FindGame( ProjectRoot, Error ); // エディターやほかの構成の情報を拾わない。
	return Exe.IsEmpty() ? FString() : Exe.LeftChop( 4 ) + ".live.json";
}

void CEditorPlaySession::Initialize( const FString& ProjectRoot, bool bHeadless )
{
	if ( !Connection )
	{
		Root = ProjectRoot.IsEmpty() ? FString() : NFileSystem::GetFullPath( ProjectRoot );
		bWithoutWindow = bHeadless;
	}
}

void CEditorPlaySession::Start( FWorldEditorState& World )
{
	using NEditorCulture::Text;
	if ( Connection || World.Session.IsGizmoDragging() )
	{
		return;
	}
	LastCapturePath.Reset();
	CaptureError.Reset();
	bFailed = true;
	FString Error; // 起動側の失敗はゲームを開く前に表示する。
	const FString Exe = FindGame( Root, Error ); // 現在のビルド状態を開始のたびに確認する。
	if ( Exe.IsEmpty() )
	{
		NWorldEditorUI::SetStatus( World, Error, true );
		return;
	}
	const auto& Session = World.Session; // 保存・選択・履歴を変更せず、開始時の視点を取り出す。
	FCamera View = FCamera::MakePerspective( Session.Camera.GetEye(), Session.Camera.Target, World.View.FovY ); // 編集画面と同じ縦の視野角。
	View.Near = World.View.Near;
	View.Far = World.View.Far;
	const FString TextData = FWorldPlaySnapshot::Encode( Session.Document.Get(), Session.FilePath, View ); // 名前を付けていないワールドも扱う。
	if ( TextData.IsEmpty() )
	{
		NWorldEditorUI::SetStatus( World, Text( "ワールドと視点を確認してください", "Check the world and camera" ), true );
		return;
	}
	const EMode Next = GetMode(); // 選択した方式を子の起動時に確定する。
	const FString Backend = Next == EMode::NewWindow ? FString() : bWithoutWindow ? FString( "null" ) : NBackendInfo::GetName(); // 中央表示だけは同じ描画実装を使う。
	Connection = NPlayProcess::Launch( Exe, Root, TextData, bWithoutWindow, Backend.IsEmpty() ? nullptr : *Backend );
	if ( Connection )
	{
		bEditorShowAll = World.bShowAllColliders;
		bEditorShowSelected = World.bShowSelectedColliders;
		World.SetColliderView( FWorldEditorState::EColliderView::Off );
		bLastCollisionView = false;
	}
	bObserver = Next == EMode::Simulate;
	if ( bObserver )
	{
		Mode = EMode::Viewport;
		SendInput( {} );
	}
	bFailed = !Connection;
	NWorldEditorUI::SetStatus( World, bFailed ? Text( "ゲームを起動できません", "Game launch failed" ) : Text( "プレイを開始", "Starting play" ), bFailed );
}

void CEditorPlaySession::Tick( FWorldEditorState& World )
{
	if ( IsViewport() && bRetryInput )
	{
		SendInput( {} );
	}
	if ( IsReady() && World.bShowAllColliders != bLastCollisionView )
	{
		bLastCollisionView = World.bShowAllColliders;
		Connection->Send( bLastCollisionView ? NPlayProcess::EAction::ShowCollision : NPlayProcess::EAction::HideCollision );
	}
	if ( Connection && bCapturing )
	{
		using NEditorCulture::Text;
		bool bSaved = false; // 保存の失敗をプレイ自体の失敗とは分ける。
		FString Message; // 保存名または失敗理由。
		if ( Connection->ReadCapture( bSaved, Message ) )
		{
			bCapturing = false;
			if ( bSaved )
			{
				LastCapturePath = Message;
			}
			else
			{
				CaptureError = Message.IsEmpty() ? FString( Text( "ゲームのログを確認してください", "Check the game log" ) ) : Message;
			}
			NWorldEditorUI::SetStatus( World, bSaved ? LastCapturePath : CaptureError, !bSaved );
		}
	}
	if ( Connection && !Connection->IsRunning() )
	{
		using NEditorCulture::Text;
		bFailed = Connection->HasFailed();
		if ( IsViewport() )
		{
			if ( auto* Images = GetAppSubsystem<ISharedViewport>() )
			{
				Images->ReleaseImages();
			}
		}
		if ( bCapturing )
		{
			bCapturing = false;
			CaptureError = Text( "保存結果を受け取る前にプレイが終了しました", "Play ended before capture completed" );
		}
		World.bShowAllColliders = bEditorShowAll;
		World.bShowSelectedColliders = bEditorShowSelected;
		Connection.Reset();
		bInput = false;
		bObserver = false;
		bDrawn = false;
		bRetryInput = false;
		PreviousMouse = {};
		bStopping = false;
		NWorldEditorUI::SetStatus( World, bFailed ? Text( "プレイ失敗   ゲームのログを確認", "Play failed   Check the game log" ) : Text( "プレイ終了", "Play ended" ), bFailed );
	}
}

void CEditorPlaySession::Pause()
{
	if ( IsReady() && !IsPaused() )
	{
		Connection->Send( NPlayProcess::EAction::Pause );
	}
}

void CEditorPlaySession::Resume()
{
	if ( IsPaused() )
	{
		Connection->Send( NPlayProcess::EAction::Resume );
	}
}

void CEditorPlaySession::Step()
{
	if ( IsPaused() )
	{
		Connection->Send( NPlayProcess::EAction::Step );
	}
}

void CEditorPlaySession::Capture()
{
	if ( IsReady() && !bCapturing )
	{
		LastCapturePath.Reset();
		CaptureError.Reset();
		bCapturing = true;
		Connection->Send( NPlayProcess::EAction::Capture );
	}
}

void CEditorPlaySession::Stop()
{
	if ( Connection && !bStopping )
	{
		ReleaseInput();
		bStopping = true;
		Connection->Send( NPlayProcess::EAction::Stop );
	}
}

bool CEditorPlaySession::CanEmbed() const
{
	return bWithoutWindow || GetAppSubsystem<ISharedViewport>() != nullptr;
}

void CEditorPlaySession::SendInput( const FViewportInput& Input )
{
	if ( IsViewport() && !bStopping )
	{
		FViewportInput Sample = Input; // 操作先の変更とその画面に対する入力を同時に渡す。
		Sample.bObserver = bObserver;
		bRetryInput = !Connection->SendInput( Sample );
	}
}

void CEditorPlaySession::ReleaseInput()
{
	if ( bInput )
	{
		bInput = false;
		PreviousMouse = {};
		SendInput( {} );
	}
}

void CEditorPlaySession::ToggleObserver()
{
	if ( IsViewport() && IsReady() )
	{
		bObserver = !bObserver;
		bInput = false;
		PreviousMouse = {};
		SendInput( {} );
	}
}

void CEditorPlaySession::EndWorkspace( bool bOpen )
{
	if ( IsViewport() && !bOpen )
	{
		Stop();
	}
	else if ( !bDrawn )
	{
		ReleaseInput();
	}
	bDrawn = false;
}

void CEditorPlaySession::DrawPlayViewport()
{
	using NEditorCulture::Text;
	const ImVec2 Origin = ImGui::GetCursorScreenPos(); // ドッキングを外しても同じ画面座標を使う。
	const ImVec2 Area = ImGui::GetContentRegionAvail(); // 別パネルやタブを除いた範囲。
	if ( !IsViewport() || Area.x < 1.0f || Area.y < 1.0f )
	{
		return;
	}
	auto* Draw = ImGui::GetWindowDrawList(); // 通常の画像として表示し、メニューやポップアップを手前に残す。
	Draw->AddRectFilled( Origin, ImVec2( Origin.x + Area.x, Origin.y + Area.y ), IM_COL32( 12, 12, 12, 255 ) );
	int32 Width = 0; // ゲームの実際の描画幅。
	int32 Height = 0; // ゲームの実際の描画高さ。
	auto* Images = GetAppSubsystem<ISharedViewport>(); // 対応した描画実装から現在のフレームだけ借りる。
	const uint64 Image = Images && IsReady() ? Images->ReceiveImage( *Connection, Width, Height ) : 0; // 描画済みの最新画像。未到着なら次のフレームで再試行する。
	if ( !Image || Width <= 0 || Height <= 0 )
	{
		ImGui::Dummy( Area );
		return;
	}
	const float32 Scale = NMath::Min( Area.x / Width, Area.y / Height ); // パネルの形が変わっても画角と縦横比を保つ。
	const ImVec2 Size( Width * Scale, Height * Scale ); // 黒帯を除いた表示面積。
	const ImVec2 Start( Origin.x + ( Area.x - Size.x ) * 0.5f, Origin.y + ( Area.y - Size.y ) * 0.5f ); // 左上をゲームの原点にする。
	const ImVec2 End( Start.x + Size.x, Start.y + Size.y ); // 右下の表示限界。
	Draw->AddImage( Image, Start, End );
	ImGui::SetCursorScreenPos( Start );
	ImGui::InvisibleButton( "##PlaySurface", Size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle );
	bDrawn = true;
	const auto& IO = ImGui::GetIO(); // 文字入力中やメニュー操作時はゲームを操作しない。
	const bool bOver = ImGui::IsItemHovered() || ImGui::IsItemActive(); // ドラッグ中は端を越えてもボタン解放を届ける。
	const bool bClick = ImGui::IsMouseClicked( 0 ) || ImGui::IsMouseClicked( 1 ) || ImGui::IsMouseClicked( 2 ); // 余白や別パネルを押したら解放する。
	const bool bFocus = ImGui::IsWindowFocused() && !IO.AppFocusLost && !IO.WantTextInput && !ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopup ) && !ImGui::GetDragDropPayload(); // 別の画面への入力を混ぜない。
	if ( !bFocus || ( bClick && !bOver ) )
	{
		ReleaseInput();
	}
	else if ( bOver && bClick )
	{
		bInput = true;
	}
	if ( bInput )
	{
		FViewportInput Sample; // 再生に使ったキーやコンパイルの組み合わせをゲームへ渡さない。
		if ( auto* Input = GetAppSubsystem<IInput>() )
		{
			const bool bDetached = ImGui::GetWindowViewport() != ImGui::GetMainViewport(); // 別窓での操作を主窓のフォーカスで拒否しない。
			for ( int32 Index = 0; Index < static_cast<int32>( EKey::Count ); ++Index )
			{
				const EKey Key = static_cast<EKey>( Index ); // 文字配列や追加キーも通常のゲームと共通。
				const bool bReserved = Key == EKey::F3 || Key == EKey::F8 || Key == EKey::Escape || Key == EKey::Pause || ( Key == EKey::F1 && IO.KeyShift ) || ( Key == EKey::F11 && IO.KeyCtrl && IO.KeyAlt ) || ( Key == EKey::C && IO.KeyAlt && !IO.KeyCtrl && !IO.KeyShift ); // 再生制御は親だけが処理する。
				Sample.Keys[Index] = !bReserved && ( bDetached ? IsPanelKeyDown( Key ) : Input->IsKeyDown( Key ) );
			}
		}
		auto& Mouse = Sample.Mouse; // ゲーム側に見える座標の差から移動量も求める。
		Mouse.bFocused = true;
		Mouse.bHorizontalWheelSupported = true;
		Mouse.bPositionValid = ImGui::IsMousePosValid();
		if ( Mouse.bPositionValid )
		{
			Mouse.X = NMath::Clamp( static_cast<int32>( ( IO.MousePos.x - Start.x ) / Scale ), 0, Width - 1 );
			Mouse.Y = NMath::Clamp( static_cast<int32>( ( IO.MousePos.y - Start.y ) / Scale ), 0, Height - 1 );
			Mouse.DeltaX = PreviousMouse.bPositionValid ? Mouse.X - PreviousMouse.X : 0;
			Mouse.DeltaY = PreviousMouse.bPositionValid ? Mouse.Y - PreviousMouse.Y : 0;
		}
		if ( bOver )
		{
			Mouse.WheelX = IO.MouseWheelH;
			Mouse.WheelY = IO.MouseWheel;
			for ( int32 Button = 0; Button < IM_ARRAYSIZE( IO.MouseDown ); ++Button )
			{
				if ( IO.MouseDown[Button] )
				{
					Mouse.Buttons |= 1u << Button;
				}
			}
		}
		SendInput( Sample );
		PreviousMouse = Mouse;
	}
	const ImU32 Accent = bObserver ? IM_COL32( 238, 174, 50, 225 ) : IM_COL32( 50, 186, 91, 225 ); // ゲーム操作と自由カメラを細い枠で区別する。
	Draw->AddRect( Start, End, Accent, 0.0f, 0, 2.0f );
	const char* Hint = bInput ? Text( "Shift+F1  マウスを解放", "Shift+F1  Release Mouse" ) : bObserver ? Text( "自由カメラ   F8", "Simulate   F8" ) : Text( "クリックで操作", "Click for Control" ); // 長い操作説明を常時置かない。
	const ImVec2 Label = ImGui::CalcTextSize( Hint ); // 幅の狭いタブでは映像を優先する。
	if ( Size.x > Label.x + 24 && Size.y > Label.y + 24 )
	{
		Draw->AddRectFilled( ImVec2( Start.x + 6, Start.y + 6 ), ImVec2( Start.x + Label.x + 18, Start.y + Label.y + 12 ), IM_COL32( 15, 15, 15, 180 ), 3.0f );
		Draw->AddText( ImVec2( Start.x + 12, Start.y + 9 ), IM_COL32_WHITE, Hint );
	}
}

FString CEditorPlaySession::GetLiveSessionKey() const
{
	return Connection ? NPlayProcess::LiveKey( Root, Connection.Get() ) : FString();
}
