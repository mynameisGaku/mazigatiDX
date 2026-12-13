// SPDX-License-Identifier: MIT
#include "EditorPlaySession.h"

#include "Library/Core/File/File.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/Framework/World/Runtime/WorldPlaySnapshot.h"
#include "Library/Platform/System/FileSystem.h"

namespace
{
	// ゲームのビルドが出力する形式番号だけを信頼し、他のツールや古い実行ファイルを起動しない。
	FString FindGame( const FString& Root, FString& Error )
	{
		using NEditorCulture::Text;
#if defined( _DEBUG )
		const FString Directory = Root / "x64/Debug"; // デバッグ用のゲームと C++ のビルドを一致させる。
#else
		const FString Directory = Root / "x64/Release"; // リリース用のゲームだけを探す。
#endif
		FString Found; // 複数あるときは無関係な実行ファイルを選ばない。
		if ( !Root.IsEmpty() && NFileSystem::DirectoryExists( Root / "Assets" ) )
		{
			for ( const FString& Name : NFileSystem::ListFiles( Directory, "*.play" ) )
			{
				const FString Marker = Directory / Name; // 実行ファイル名は同じフォルダーの同名に限る。
				const FString Exe = Marker.LeftChop( 5 ) + ".exe"; // 形式番号ファイルの中からパスは読み込まない。
				TArray<uint8> Bytes; // ビルドが書いた短い形式番号。
				if ( !Name.EndsWith( ".play" ) || !NFileSystem::FileExists( Exe ) || NFileSystem::GetFileSize( Marker ) > 16 || !NFile::ReadAllBytes( Marker, Bytes ) || Bytes.IsEmpty() || FString( reinterpret_cast<const char*>( Bytes.GetData() ), Bytes.Num() ).TrimStartAndEnd() != "1" )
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
	Connection = NPlayProcess::Launch( Exe, Root, TextData, bWithoutWindow );
	bFailed = !Connection;
	NWorldEditorUI::SetStatus( World, bFailed ? Text( "ゲームを起動できません", "Game launch failed" ) : Text( "プレイを開始", "Starting play" ), bFailed );
}

void CEditorPlaySession::Tick( FWorldEditorState& World )
{
	if ( Connection && !Connection->IsRunning() )
	{
		using NEditorCulture::Text;
		bFailed = Connection->HasFailed();
		Connection.Reset();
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

void CEditorPlaySession::Stop()
{
	if ( Connection && !bStopping )
	{
		bStopping = true;
		Connection->Send( NPlayProcess::EAction::Stop );
	}
}

FString CEditorPlaySession::GetLiveSessionKey() const
{
	return Connection ? NPlayProcess::LiveKey( Root, Connection.Get() ) : FString();
}
