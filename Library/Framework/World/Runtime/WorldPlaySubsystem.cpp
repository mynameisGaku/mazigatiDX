// SPDX-License-Identifier: MIT
#include "WorldPlaySubsystem.h"

#include "Library/Core/Interfaces/Input/IInput.h"
#include "Library/Core/Interfaces/Platform/IPlatform.h"
#include "Library/Core/Log/Log.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/World/Runtime/WorldSpawner.h"
#include "Library/Framework/World/Runtime/WorldView.h"
#include "Library/Platform/System/CommandLine.h"

DEFINE_LOG_CATEGORY_STATIC( LogWorldPlay, Log )
REGISTER_SUBSYSTEM( CWorldPlaySubsystem )

bool CWorldPlaySubsystem::ShouldCreateSubsystem( CGameInstance& GameInstance ) const
{
	return NCommandLine::GetValue( "play-session" ).IsSet() || NCommandLine::GetValue( "play-world" ).IsSet();
}

void CWorldPlaySubsystem::Initialize( FSubsystemCollection& Collection )
{
	const auto Path = NCommandLine::GetValue( "play-world" ); // 単体起動では保存済みのワールドを指定する。
	if ( const auto Token = NCommandLine::GetValue( "play-session" ) )
	{
		FString Text; // 起動元がこのゲームだけに渡した複製。
		Connection = NPlayProcess::Connect( Token.GetValue(), Text );
		if ( Path.IsSet() || !Connection || !Snapshot.Decode( Text ) )
		{
			Fail( "Invalid play session" );
		}
		return;
	}

	Snapshot.WorldPath = Path.Get( FString() );
	auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // 通常のワールドと同じアセット読込先を使う。
	const auto World = Assets && !Snapshot.WorldPath.IsEmpty() ? Assets->LoadWorld( Snapshot.WorldPath ) : nullptr; // 配置元の名前は入れ子の循環検査にも使う。
	if ( !World || NWorld::HasErrors( NWorld::ValidateWorld( World->GetDefinition(), nullptr, Snapshot.WorldPath ) ) )
	{
		Fail( "Cannot load world" );
		return;
	}
	Snapshot.Definition = World->GetDefinitionShared();
	// 視点の指定がない単体起動は原点付近を右上から見下ろす。
	Snapshot.Camera = FCamera::MakePerspective( FVector3( 6.1f, 6.2f, -8.9f ), FVector3( 0, 1, 0 ), 0.8f );
}

bool CWorldPlaySubsystem::SpawnWorld( CScene& Scene, const FWorldBindings& Bindings )
{
	if ( bSpawned || bFailed || !Snapshot.Definition || Scene.GetGameInstance() != GetGameInstance() )
	{
		return false;
	}
	FWorldSpawnOptions Options; // 未保存でも参照は元の Assets を起点にたどる。
	Options.WorldPath = Snapshot.WorldPath;
	const FWorldInstance World = NWorld::Spawn( Scene, Snapshot.Definition, Bindings, Options ); // 物体の寿命は通常のシーンが持つ。
	const auto& Report = World.GetReport(); // 画像の欠落などは通常の配置と同じ警告にする。
	for ( const FString& Warning : Report.Warnings )
	{
		LOG( LogWorldPlay, Warning, "%s", *Warning );
	}
	NWorld::AttachView( Scene, Snapshot.Camera, Snapshot.Definition->Settings.Environment );
	bSpawned = true;
	LOG( LogWorldPlay, Log, "World ready: %s (%d spawned, %d bound, %d skipped)", *Snapshot.WorldPath, Report.NumSpawned, Report.NumBound, Report.NumSkipped );
	return true;
}

bool CWorldPlaySubsystem::BeginFrame( float32& DeltaTime )
{
	if ( bFailed )
	{
		return false;
	}
	using NPlayProcess::EAction;
	EAction Action = Connection ? Connection->Receive() : EAction::None; // 一コマにつき一操作。停止を常に先に扱う。
	const auto* Input = GetAppSubsystem<IInput>(); // ゲームのウィンドウで押されたキーも同じ処理に集める。
	if ( Action == EAction::Stop || ( Input && Input->IsKeyPressed( EKey::Escape ) ) )
	{
		GetAppSubsystem<IPlatform>()->RequestExit();
		DeltaTime = 0.0f;
		return false;
	}
	if ( bSpawned && Action == EAction::None && Input && Input->IsKeyPressed( EKey::Pause ) )
	{
		Action = Clock.IsPaused() ? EAction::Resume : EAction::Pause;
	}
	switch ( Action )
	{
	case EAction::Pause:
		Clock.Pause();
		break;
	case EAction::Resume:
		Clock.Resume();
		break;
	case EAction::Step:
		if ( Clock.IsPaused() )
		{
			Clock.Step();
		}
		break;
	default:
		break;
	}
	if ( Action != EAction::None )
	{
		LOG( LogWorldPlay, Log, "Play %s", Action == EAction::Step ? "step" : Clock.IsPaused() ? "paused" : "resumed" );
		if ( Connection && bSpawned )
		{
			Connection->Report( Clock.IsPaused() );
		}
	}
	DeltaTime = Clock.Apply( DeltaTime );
	return !Clock.IsPaused() || DeltaTime > 0.0f;
}

void CWorldPlaySubsystem::EndFrame()
{
	if ( !bSpawned )
	{
		Fail( "The starting scene did not spawn the requested world" );
	}
	else if ( Connection && !Connection->IsReady() )
	{
		Connection->Report( Clock.IsPaused() );
	}
}

void CWorldPlaySubsystem::Fail( const char* Reason )
{
	bFailed = true;
	LOG( LogWorldPlay, Error, "%s: %s", Reason, *Snapshot.WorldPath );
	if ( Connection )
	{
		Connection->Report( false, true );
	}
	GetAppSubsystem<IPlatform>()->RequestExit();
}
