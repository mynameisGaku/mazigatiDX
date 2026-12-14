// SPDX-License-Identifier: MIT
#include "WorldPlaySubsystem.h"

#include "Library/Core/Interfaces/Input/IInput.h"
#include "Library/Core/Interfaces/Input/IViewportInput.h"
#include "Library/Core/Interfaces/Platform/IPlatform.h"
#include "Library/Core/Interfaces/Render/ISharedViewport.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Memory/Memory.h"
#include "Library/Core/Time/PlatformTime.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/DebugView/DebugViews.h"
#include "Library/Framework/Engine/BackendInfo.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Input/EMouseButton.h"
#include "Library/Framework/World/Runtime/WorldExport.h"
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
		if ( Path.IsSet() || !Connection || Connection->HasFailed() || !Snapshot.Decode( Text ) )
		{
			Fail( "Invalid play session" );
			return;
		}
		if ( Connection->IsViewport() )
		{
			InputSink = GetAppSubsystem<IViewportInput>();
			if ( !InputSink )
			{
				Fail( "Viewport input is unavailable" );
				return;
			}
			InputSink->SetViewportInput( &Viewport );
			// 画面を作らない自動検査でも入力とカメラは同じ手順で扱う。
			if ( !NBackendInfo::IsNull() )
			{
				Sender = GetAppSubsystem<ISharedViewport>();
				if ( !Sender || !Sender->StartSending( *Connection ) )
				{
					Fail( "Viewport sharing is unavailable" );
				}
			}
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

void CWorldPlaySubsystem::Deinitialize()
{
	if ( Sender )
	{
		Sender->StopSending();
		Sender = nullptr;
	}
	if ( InputSink )
	{
		InputSink->SetViewportInput( nullptr );
		InputSink = nullptr;
	}
	Connection.Reset();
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
	NWorld::AttachPlayView( Scene, World, *Snapshot.Definition, Snapshot.Camera );
	bSpawned = true;
	LOG( LogWorldPlay, Log, "World ready: %s (%d spawned, %d bound, %d skipped)", *Snapshot.WorldPath, Report.NumSpawned, Report.NumBound, Report.NumSkipped );
	return true;
}

void CWorldPlaySubsystem::UpdateViewportInput( float32 DeltaTime )
{
	// 入力が届かなかったコマは押し続ける状態だけを残す。移動量やホイールは一度だけ反映する。
	Viewport.Mouse.DeltaX = 0;
	Viewport.Mouse.DeltaY = 0;
	Viewport.Mouse.WheelX = 0.0f;
	Viewport.Mouse.WheelY = 0.0f;
	constexpr int32 MaxSamples = 32; // 連続した移動はまとめ、送り手が速くても更新を止めない。
	FViewportInput Next; // 押下と解放の間には必ずゲームが一回入力を読めるようにする。
	for ( int32 Index = 0; Index < MaxSamples && Connection->ReadInput( Next ); ++Index )
	{
		const bool bSwitch = Next.bObserver != Viewport.bObserver || Next.Mouse.bFocused != Viewport.Mouse.bFocused; // 操作先の異なる移動量は混ぜない。
		const bool bEdge = bSwitch || Next.Mouse.Buttons != Viewport.Mouse.Buttons || FMemory::Memcmp( Next.Keys, Viewport.Keys, sizeof( Next.Keys ) ) != 0; // 状態が切り替わったコマを残す。
		if ( !bSwitch )
		{
			Next.Mouse.DeltaX += Viewport.Mouse.DeltaX;
			Next.Mouse.DeltaY += Viewport.Mouse.DeltaY;
			Next.Mouse.WheelX += Viewport.Mouse.WheelX;
			Next.Mouse.WheelY += Viewport.Mouse.WheelY;
		}
		Viewport = Next;
		if ( bEdge )
		{
			break;
		}
	}

	if ( bSpawned && Viewport.bObserver != bObserver )
	{
		if ( Viewport.bObserver )
		{
			StartObserver();
		}
		bObserver = Viewport.bObserver;
		Connection->ReportObserver( bObserver );
	}
	if ( bObserver && Viewport.Mouse.bFocused )
	{
		MoveObserver( DeltaTime );
	}

	FViewportInput Game = !Viewport.bObserver && Viewport.Mouse.bFocused ? Viewport : FViewportInput(); // 自由カメラや他のパネルの操作はゲームへ渡さない。
	Game.Keys[static_cast<int32>( EKey::Pause )] = false;
	Game.Keys[static_cast<int32>( EKey::Escape )] = false;
	Game.Keys[static_cast<int32>( EKey::F8 )] = false;
	Game.Mouse.PressedButtons = Game.Mouse.Buttons & ~GameButtons;
	Game.Mouse.ReleasedButtons = GameButtons & ~Game.Mouse.Buttons;
	GameButtons = Game.Mouse.Buttons;
	InputSink->SetViewportInput( &Game );
}

void CWorldPlaySubsystem::StartObserver()
{
	ObserverCamera = Snapshot.Camera;
	if ( CScene* Scene = GetGameInstance()->GetSceneManager().GetCurrentScene() )
	{
		NWorld::GetViewCamera( *Scene, ObserverCamera, false );
	}
	// 離れた位置の座標系で視点を動かす。傾いたカメラからでも初回の操作で上下が跳ねない。
	ObserverFrame = FTransform( ObserverCamera.Position, FQuaternion::LookRotation( ObserverCamera.GetForward(), ObserverCamera.GetUpVector() ) );
	Navigation.Yaw = 0.0f;
	Navigation.Pitch = 0.0f;
	Navigation.Distance = NMath::Clamp( ( ObserverCamera.Target - ObserverCamera.Position ).Length(), FEditorCamera::MinDistance, FEditorCamera::MaxDistance );
	Navigation.Target = FVector3::Forward * Navigation.Distance;
}

void CWorldPlaySubsystem::MoveObserver( float32 DeltaTime )
{
	const FMouseState& Mouse = Viewport.Mouse; // エディターがゲーム画面の座標に換算して渡す。
	const auto Down = [&]( EKey Key ) { return Viewport.Keys[static_cast<int32>( Key )]; }; // フォーカスのある画面のキー。
	const auto Held = [&]( EMouseButton Button ) { return ( Mouse.Buttons & ( 1u << static_cast<uint8>( Button ) ) ) != 0; }; // 押し続けているマウスのボタン。
	const float32 X = static_cast<float32>( Mouse.DeltaX ); // 今回だけ適用する横移動。
	const float32 Y = static_cast<float32>( Mouse.DeltaY ); // 今回だけ適用する縦移動。
	if ( Held( EMouseButton::Right ) )
	{
		const auto Axis = [&]( EKey Plus, EKey Minus ) { return ( Down( Plus ) ? 1.0f : 0.0f ) - ( Down( Minus ) ? 1.0f : 0.0f ); }; // 二つのキーから移動量を決める。
		const FVector3 Fly( Axis( EKey::D, EKey::A ), Axis( EKey::E, EKey::Q ), Axis( EKey::W, EKey::S ) ); // 視点基準の右、上、前。
		if ( X == 0.0f && Y == 0.0f && Fly.LengthSquared() == 0.0f )
		{
			return;
		}
		Navigation.LookAround( X, Y );
		const float32 Speed = Navigation.Distance * 0.8f * ( Down( EKey::LeftShift ) || Down( EKey::RightShift ) ? 3.0f : 1.0f ); // 編集画面の移動速度に合わせる。
		Navigation.MoveLocal( Fly * ( Speed * DeltaTime ) );
	}
	else if ( Held( EMouseButton::Middle ) && ( X != 0.0f || Y != 0.0f ) )
	{
		const auto* Platform = GetAppSubsystem<IPlatform>(); // 解像度はプレイヤー側の画面を使う。
		const FEditorViewport View{ Platform->GetScreenWidth(), Platform->GetScreenHeight(), ObserverCamera.FovY, ObserverCamera.Near, ObserverCamera.Far }; // 視野角に合わせた平行移動量を求める。
		Navigation.Pan( View, X, Y );
	}
	else if ( Held( EMouseButton::Left ) && ( Down( EKey::LeftAlt ) || Down( EKey::RightAlt ) ) && ( X != 0.0f || Y != 0.0f ) )
	{
		Navigation.Orbit( X, Y );
	}
	else if ( Mouse.WheelY != 0.0f )
	{
		Navigation.Zoom( Mouse.WheelY );
	}
	else
	{
		return;
	}
	ObserverCamera.Position = ObserverFrame.TransformPoint( Navigation.GetEye() );
	ObserverCamera.Target = ObserverFrame.TransformPoint( Navigation.Target );
	ObserverCamera.Up = ObserverFrame.TransformDirection( Navigation.GetUp() );
}

bool CWorldPlaySubsystem::BeginFrame( float32& DeltaTime )
{
	if ( bFailed )
	{
		return false;
	}
	if ( Connection && Connection->HasFailed() )
	{
		Fail( "Play session failed" );
		DeltaTime = 0.0f;
		return false;
	}
	if ( InputSink )
	{
		UpdateViewportInput( DeltaTime );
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
	if ( Action == EAction::ShowCollision || Action == EAction::HideCollision )
	{
		// 一時停止中も表示だけを変える。物理のないシーンを停止させない。
		const bool bShow = Action == EAction::ShowCollision; // エディターから受け取った状態を直接反映する。
		const bool bApplied = FDebugViewRegistry::Global().SetEnabled( "Physics", bShow ); // 実際に登録された物理ワールドの描画を使う。
		LOG( LogWorldPlay, Log, "Play collision %s", bApplied ? bShow ? "on" : "off" : "unavailable" );
		Action = EAction::None;
	}
	if ( bSpawned && Action == EAction::None && Input && Input->IsKeyPressed( EKey::Pause ) )
	{
		Action = Clock.IsPaused() ? EAction::Resume : EAction::Pause;
	}
	switch ( Action )
	{
	case EAction::Capture:
	{
		// 更新前の確定した配置を保存する。一時停止中でも時計やコマ送りの状態には触れない。
		const auto Time = NPlatformTime::GetLocalClock(); // 同じプレイ中の複数の記録を時刻で区別する。
		const FString Path = FString::Printf( "Worlds/Captures/Play_%04d%02d%02d_%02d%02d%02d_%03d.gxworld", Time.Year, Time.Month, Time.Day, Time.Hour, Time.Minute, Time.Second, Time.Millisecond ); // 既存ファイルを上書きしない。
		const auto* Scene = bSpawned ? GetGameInstance()->GetSceneManager().GetCurrentScene() : nullptr; // 開始直後や遷移中の空のシーンは記録しない。
		FString Error = "保存できるシーンがありません。"; // 保存時に失敗した場合は具体的な理由に置き換える。
		const bool bSaved = Scene && NWorld::ExportScene( *Scene, Path, Error ); // エディターに受け渡すのは成否とファイル名だけ。
		Connection->ReportCapture( bSaved, bSaved ? Path : Error );
		if ( bSaved )
		{
			LOG( LogWorldPlay, Log, "Saved play world: %s", *Path );
		}
		else
		{
			LOG( LogWorldPlay, Warning, "Cannot capture play world: %s", *Error );
		}
		break;
	}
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
	if ( Action != EAction::None && Action != EAction::Capture )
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
