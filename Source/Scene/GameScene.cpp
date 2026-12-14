// SPDX-License-Identifier: MIT
#include "GameScene.h"

#include "Library/Core/Interfaces/Input/IGamepadInput.h"
#include "Library/Core/Interfaces/Input/IInput.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/LiveCoding/LiveGameClass.h"
#include "Library/Framework/LiveCoding/LiveGameClassSubsystem.h"
#include "Library/Framework/Render/Draw/ImmediateDraw.h"
#include "Library/Framework/World/Definition/WorldBuilder.h"
#include "Library/Framework/World/Mesh/EditMeshPrimitives.h"
#include "Library/Framework/World/Runtime/WorldPlaySubsystem.h"
#include "Library/Framework/World/Runtime/WorldSpawner.h"
#include "Library/Physics/DebugDraw/PhysicsDebugView.h"
#include "Source/Object/OrbitMarker.h"
#include "Source/Object/PhysicsObjects.h"

DEFINE_LOG_CATEGORY_STATIC( LogGameScene, Log )
REGISTER_LIVE_GAME_CLASS( CGameScene )

#if !defined( MAZIGATI_LIVE_CLASS_DLL )
// 初期化処理はゲーム本体でだけ実行し、配置や物理の所有権を差し替え先に移さない。
namespace
{
	constexpr int32 NumInitialBalls = 5; // 初期配置の球の数。操作で追加する球はこの続きから作る。

	// 親からの距離と回転速度を設定し、通常表示と同じ大きさの立方体を作る。
	void DescribeMarker( FWorldObject& Object, const FVector3& Position, float32 Spin, int32 HalfSize, const FColor32& Color )
	{
		Object.Transform.Position = Position;
		Object.SetClassProp( Object.ActorClass, FWorldProp::MakeFloat( "SpinDegreesPerSecond", Spin ) );
		Object.SetClassProp( Object.ActorClass, FWorldProp::MakeInt( "HalfSizePixels", HalfSize ) );
		const float32 Extent = static_cast<float32>( HalfSize ) / NSampleView::PixelsPerMeter; // ピクセルからメートルへ換算する。
		NSampleView::SetMesh( Object, NEditMesh::MakeBox( FVector3::One * ( 2.0f * Extent ) ), Extent, Color );
	}

	// ワールドに置かれた後の姿勢で剛体を作る。通常のゲームだけ 2D 表示を有効にする。
	void PlaceGameObject( FWorldSpawnContext& Context )
	{
		const bool bSprite = GetGameInstanceSubsystem<CWorldPlaySubsystem>() == nullptr; // ワールド再生は 3D メッシュが表示を担当する。
		const auto& Mesh = Context.Definition.Mesh; // 両方の表示に使う色の参照元。
		const FColor32 Color = Mesh && !Mesh->Materials.IsEmpty() ? Mesh->Materials[0].Color : FColor32::White; // 材質がなければ白。
		if ( auto* Ball = dynamic_cast<CPhysicsBall*>( &Context.Object ) )
		{
			Ball->StartPhysics( bSprite, Color );
		}
		else if ( bSprite )
		{
			if ( auto* Marker = dynamic_cast<COrbitMarker*>( &Context.Object ) )
			{
				Marker->EnableSprite( Color );
			}
			else if ( auto* Floor = dynamic_cast<CPhysicsFloor*>( &Context.Object ); Floor && Context.Definition.Collider )
			{
				Floor->EnableSprite( Context.WorldTransform.Position, Context.Definition.Collider->Size );
			}
		}
	}
}

bool CGameScene::BuildWorld( FWorldDefinition& Out, FString& OutError )
{
	FWorldBuilder World( "Game" ); // 配置番号は名前や追加順が変わっても同じものを使う。
	FWorldObject& Floor = World.Spawn<CPhysicsFloor>( 1, "Floor" ); // 画面の下端に置く静的な箱。
	Floor.Transform.Position = FVector3( 12.8f, 0.5f, 0.0f );
	FWorldCollider& Box = Floor.Collider.Emplace(); // 標準のワールド部品が物理の箱を作る。
	Box.Size = FVector3( 24.0f, 1.0f, 4.0f );
	NSampleView::SetMesh( Floor, NEditMesh::MakeBox( Box.Size ), Box.Size.y * 0.5f, FColor32::Gray );

	for ( int32 Index = 0; Index < NumInitialBalls; ++Index )
	{
		CPhysicsBall::Describe( World.Spawn<CPhysicsBall>( 2 + Index, FString() ), Index );
	}

	FWorldObject& Sun = World.Spawn<COrbitMarker>( 7, "Sun" ); // 親子関係の起点。
	DescribeMarker( Sun, FVector3( 20.0f, 9.0f, 0.0f ), 45.0f, 14, FColor32::Yellow );
	FWorldObject& Planet = World.Spawn<COrbitMarker>( 8, "Planet", Sun.Id ); // 太陽から 3 メートル。
	DescribeMarker( Planet, FVector3( 3.0f, 0.0f, 0.0f ), 180.0f, 9, FColor32::Blue );
	DescribeMarker( World.Spawn<COrbitMarker>( 9, "Moon", Planet.Id ), FVector3( 1.0f, 0.0f, 0.0f ), 0.0f, 5, FColor32::White );

	FWorldObject& Camera = World.Add( 10, "GameCamera" ); // エディターから再生したときに床から球までを正面から見る。
	Camera.Transform.Position = FVector3( 12.8f, 7.2f, -16.0f );
	Camera.Camera.Emplace().bAutoActivate = true;
	return World.Build( Out, OutError );
}

void CGameScene::OnEnter()
{
	FWorldSpawnerRegistry::Global().Add( "Game.Placement", PlaceGameObject );
	if ( auto* Play = GetGameInstanceSubsystem<CWorldPlaySubsystem>() )
	{
		FWorldBindings Bindings; // ワールドのタグからゲームのクラスを作る場合はここに登録する。
		bWorldPlay = Play->SpawnWorld( *this, Bindings );
		return;
	}

	auto Definition = MakeShared<FWorldDefinition>(); // 配置後も各物体が参照する初期値。
	FString Error; // 定義を組み立てられなかった理由。
	if ( !BuildWorld( *Definition, Error ) )
	{
		LOG( LogGameScene, Error, "Cannot build Game world: %s", *Error );
		return;
	}

	NPhysicsDebugView::SetLineMapper( []( FDrawContext& Draw, const FVector3& A, const FVector3& B, const FColor32& Color )
	{
		Draw.Line( NSampleView::ToScreenX( A.x ), NSampleView::ToScreenY( A.y ), NSampleView::ToScreenX( B.x ), NSampleView::ToScreenY( B.y ), Color );
	} );

	FWorldSpawnerRegistry Registry = FWorldSpawnerRegistry::Global(); // 通常の 2D 表示では編集用のメッシュを GPU に送らない。
	Registry.Remove( "Mesh" );
	FWorldSpawnOptions Options; // 共通の登録表は変更せず、この配置にだけ適用する。
	Options.Registry = &Registry;
	const FWorldInstance Instance = NWorld::Spawn( *this, Definition, FWorldBindings(), Options ); // エディター用と同じ定義を使う。
	NumSpawned = NumInitialBalls;
	if ( Instance.GetReport().NumSkipped > 0 )
	{
		LOG( LogGameScene, Warning, "Skipped %d game object(s)", Instance.GetReport().NumSkipped );
	}
	LOG( LogGameScene, Log, "Game scene started (%d initial ball(s))", NumSpawned );
}

void CGameScene::OnExit()
{
	FWorldSpawnerRegistry::Global().Remove( "Game.Placement" );
	NPhysicsDebugView::SetLineMapper( NPhysicsDebugView::FLineMapper() );
}
#endif

void CGameScene::OnTick( float32 /*DeltaTime*/ )
{
	if ( bWorldPlay )
	{
		return;
	}
	bool bSpawn = false; // 今回の入力で球を増やすか。
	bool bBackToTitle = false; // タイトル画面に戻るか。

	if ( const IInput* Input = GetAppSubsystem<IInput>() )
	{
		bSpawn = Input->IsKeyPressed( EKey::Space );
		bBackToTitle = Input->IsKeyPressed( EKey::Escape );
	}

	if ( const IGamepadInput* Gamepads = GetAppSubsystem<IGamepadInput>() )
	{
		for ( const FGamepadInfo& Device : Gamepads->GetDevices() )
		{
			const FGamepadState* State = Gamepads->GetState( Device.Id );
			if ( State == nullptr )
			{
				continue;
			}
			if ( State->IsPressed( EGamepadButton::South ) )
			{
				bSpawn = true;
			}
			if ( State->IsPressed( EGamepadButton::Back ) )
			{
				bBackToTitle = true;
			}
		}
	}

	if ( bSpawn )
	{
		SpawnBall();
	}
	if ( bBackToTitle )
	{
		LOG( LogGameScene, Log, "Back to the title (after %.1f s, %d ball(s) spawned)", GetElapsedTime(), NumSpawned );
		GetSceneManager()->ChangeScene( "Title" );
	}
}

void CGameScene::OnDraw()
{
	if ( bWorldPlay )
	{
		return;
	}
	FImmediateDraw Draw( GetDrawExecutor() ); // 通常起動だけに表示する操作案内。
	Draw.Text( 16, 40, *FString::Printf( "GAME   [Space] Spawn ball   [Esc] Title   Objects: %d", GetNumObjects() ), FColor32::White );
	if ( const auto* Live = GetGameInstanceSubsystem<CLiveGameClassSubsystem>(); Live && Live->HasRequestedBuild() )
	{
		Draw.TextF( 16, 64, FColor32::White, "%s   [Ctrl+Alt+F11]", *Live->GetStatus() );
	}
}

void CGameScene::SpawnBall()
{
	SpawnObject<CPhysicsBall>( NumSpawned );
	++NumSpawned;
}
