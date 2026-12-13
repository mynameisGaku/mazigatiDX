// SPDX-License-Identifier: MIT
#include "PlayScene.h"

#include "Library/Core/Interfaces/Input/IInput.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/LiveCoding/LiveGameClass.h"
#include "Library/Framework/Render/Draw/ImmediateDraw.h"
#include "Library/Framework/World/Runtime/WorldPlaySubsystem.h"
#include "Library/Framework/World/Runtime/WorldSpawner.h"
#include "Source/Object/Player.h"

REGISTER_LIVE_GAME_CLASS( CPlayScene )

void CPlayScene::OnEnter()
{
	if ( auto* Play = GetGameInstanceSubsystem<CWorldPlaySubsystem>() )
	{
		FWorldBindings Bindings; // ワールドのタグからゲームのクラスを作る場合はここに登録する。
		bWorldPlay = Play->SpawnWorld( *this, Bindings );
		return;
	}

	// オブジェクトは SpawnObject で置く。シーンが所有して、毎フレーム Tick / Draw する
	SpawnObject<CPlayer>( FVector2( 640.0f, 360.0f ) );
}

void CPlayScene::OnTick( float32 DeltaTime )
{
	if ( bWorldPlay )
	{
		return;
	}
	const IInput* Input = GetAppSubsystem<IInput>();
	if ( Input != nullptr && Input->IsKeyPressed( EKey::Escape ) )
	{
		GetSceneManager()->ChangeScene( "Title" );
	}
}

void CPlayScene::OnDraw()
{
	if ( bWorldPlay )
	{
		return;
	}
	// オブジェクトの Draw() のあとに呼ばれるので、画面の手前に出る（説明の文字など）
	FImmediateDraw Screen( GetDrawExecutor() );
	Screen.Text( 16, 16, "Arrow keys / WASD: move    Esc: back to the title", FColor32::White );
}
