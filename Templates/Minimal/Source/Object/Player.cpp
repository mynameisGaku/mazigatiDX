// SPDX-License-Identifier: MIT
#include "Player.h"

#include "Library/Core/Interfaces/Input/IInput.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/LiveCoding/LiveGameClass.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Scene/Scene.h"

REGISTER_LIVE_GAME_CLASS( CPlayer )

CPlayer::CPlayer( const FVector2& InPosition )
	: Movement( InPosition )
{}

void CPlayer::Tick( float32 DeltaTime )
{
	const IInput* Input = GetAppSubsystem<IInput>(); // このフレームのキー状態。
	if ( Input == nullptr )
	{
		return;
	}

	// 矢印キーと WASD から各軸の移動方向を決める。
	FVector2 Direction( 0.0f, 0.0f );
	if ( Input->IsKeyDown( EKey::Left ) || Input->IsKeyDown( EKey::A ) )
	{
		Direction.x -= 1.0f;
	}
	if ( Input->IsKeyDown( EKey::Right ) || Input->IsKeyDown( EKey::D ) )
	{
		Direction.x += 1.0f;
	}
	if ( Input->IsKeyDown( EKey::Up ) || Input->IsKeyDown( EKey::W ) )
	{
		Direction.y -= 1.0f;
	}
	if ( Input->IsKeyDown( EKey::Down ) || Input->IsKeyDown( EKey::S ) )
	{
		Direction.y += 1.0f;
	}
	Movement.Move( Direction, DeltaTime, HalfSize );
}

void CPlayer::Draw( FDrawContext& CommandList )
{
	const FVector2& Position = Movement.GetPosition(); // このフレームの移動後の中心。
	const int32 X = static_cast<int32>( Position.x ); // 画面左端からのピクセル数。
	const int32 Y = static_cast<int32>( Position.y ); // 画面上端からのピクセル数。
	CommandList.Box( X - HalfSize, Y - HalfSize, X + HalfSize, Y + HalfSize, FColor32::Yellow );
}
