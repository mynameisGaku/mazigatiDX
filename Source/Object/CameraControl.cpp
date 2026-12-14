// SPDX-License-Identifier: MIT
#include "CameraControl.h"
#include "Library/Core/Interfaces/Input/IInput.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Component/TransformComponent.h"
#include "Library/Framework/World/Runtime/WorldScriptRegistry.h"

REGISTER_WORLD_SCRIPT( CCameraControl, CComponent )

void CCameraControl::Tick( float32 DeltaTime )
{
	const IInput* Input = GetAppSubsystem<IInput>(); // 自由カメラへ切り替えた間はゲーム入力が止まる。
	auto* Transform = GetOwner()->GetComponent<CTransformComponent>(); // カメラと同じアクターの姿勢。
	if ( !Input || !Transform )
	{
		return;
	}
	const FMouseState& Mouse = Input->GetMouseState(); // 移動量にはフレーム時間を重ねて掛けない。
	if ( Input->IsMouseButtonDown( EMouseButton::Right ) && ( Mouse.DeltaX || Mouse.DeltaY ) )
	{
		constexpr float32 Sensitivity = 0.003f; // マウス 1 画素に対応する回転角（ラジアン）。
		const auto Yaw = FQuaternion::FromAxisAngle( FVector3::Up, Sensitivity * Mouse.DeltaX ); // 親の上方向を軸に左右へ向く。
		const auto Pitch = FQuaternion::FromAxisAngle( FVector3::Right, Sensitivity * Mouse.DeltaY ); // カメラ自身の右方向を軸に上下へ向く。
		const auto Horizontal = ( Yaw * Transform->GetLocalRotation() ).Normalized(); // ほぼ真上や真下での反転を避ける。
		const auto Rotation = ( Horizontal * Pitch ).Normalized(); // 元の配置と傾きを基準にする。
		const float32 Vertical = NMath::Abs( Rotation.GetForward().y ); // 真上や真下に近い初期姿勢から離れる操作は許す。
		Transform->SetLocalRotation( Vertical < 0.9998f || Vertical < NMath::Abs( Horizontal.GetForward().y ) ? Rotation : Horizontal );
	}
	const auto Axis = [&]( EKey Plus, EKey Minus ) { return float32( Input->IsKeyDown( Plus ) ) - float32( Input->IsKeyDown( Minus ) ); }; // 両方向を押したときは移動しない。
	const FVector3 Local( Axis( EKey::D, EKey::A ), Axis( EKey::E, EKey::Q ), Axis( EKey::W, EKey::S ) ); // カメラから見た右・上・前。
	if ( Local.LengthSquared() > 0.0f )
	{
		constexpr float32 Speed = 6.0f; // 親の拡大率によらずワールド上で進む距離。
		const FTransform Pose = Transform->GetWorldTransform(); // 親の回転も含む実際の視点。
		Transform->SetWorldPosition( Pose.Position + Pose.Rotation.Rotate( Local.Normalized() ) * ( Speed * DeltaTime ) );
	}
}
