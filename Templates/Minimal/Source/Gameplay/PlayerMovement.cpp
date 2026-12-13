// SPDX-License-Identifier: MIT
#include "PlayerMovement.h"

CPlayerMovement::CPlayerMovement( const FVector2& InPosition )
	: Position( InPosition )
{}

void CPlayerMovement::Move( FVector2 Direction, float32 DeltaTime, int32 HalfSize )
{
	constexpr float32 Speed = 320.0f; // 1 秒で移動するピクセル数。
	constexpr float32 ScreenWidth = 1280.0f; // 見本の画面の幅。
	constexpr float32 ScreenHeight = 720.0f; // 見本の画面の高さ。
	const float32 Margin = static_cast<float32>( HalfSize ); // 画面端までに必要な余白。

	// 斜めの移動距離を縦横と同じにする。
	if ( Direction.x != 0.0f && Direction.y != 0.0f )
	{
		Direction = Direction * 0.70710678f;
	}
	Position = Position + Direction * ( Speed * DeltaTime );
	Position.x = NMath::Clamp( Position.x, Margin, ScreenWidth - Margin );
	Position.y = NMath::Clamp( Position.y, Margin, ScreenHeight - Margin );
}

const FVector2& CPlayerMovement::GetPosition() const
{
	return Position;
}
