// SPDX-License-Identifier: MIT
#include "Mover.h"
#include "Library/Core/Interfaces/Input/IInput.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Component/TransformComponent.h"
#include "Library/Framework/World/Runtime/WorldScriptRegistry.h"

REGISTER_WORLD_SCRIPT( CMover, CComponent )

void CMover::Tick( float32 DeltaTime )
{
	const IInput* Input = GetAppSubsystem<IInput>(); // 通常起動とエディターからの再生で共通の入力。
	auto* Transform = GetOwner()->GetComponent<CTransformComponent>(); // 位置は所有者の既存の部品から取得する。
	if ( !Input || !Transform )
	{
		return;
	}
	const auto Axis = [&]( EKey Plus, EKey Minus ) { return float32( Input->IsKeyDown( Plus ) ) - float32( Input->IsKeyDown( Minus ) ); }; // 逆向きの同時押しは相殺する。
	const float32 Horizontal = Axis( EKey::Right, EKey::Left ); // 右を正とする移動量。
	const float32 Vertical = Axis( EKey::Up, EKey::Down ); // 上を正とする移動量。
	const FVector3 Direction = Plane == EMovePlane::XZ ? FVector3( Horizontal, 0, Vertical ) : ( Plane == EMovePlane::XY ? FVector3( Horizontal, Vertical, 0 ) : FVector3( 0, Vertical, Horizontal ) ); // 選択した平面の二軸へ振り分ける。
	if ( Direction.LengthSquared() > 0.0f )
	{
		const int32 Multiplier = Input->IsKeyDown( EKey::LeftShift ) || Input->IsKeyDown( EKey::RightShift ) ? SprintMultiplier : 1; // 左右の同時押しでも倍率は一度だけ掛ける。
		Transform->SetWorldPosition( Transform->GetWorldPosition() + Direction.Normalized() * ( Speed * Multiplier * DeltaTime ) );
	}
}
