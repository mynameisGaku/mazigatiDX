// SPDX-License-Identifier: MIT
#include "OrbitMarker.h"

#include "Library/Core/Interfaces/Inspector/IPropertyInspector.h"
#include "Library/Framework/Component/TransformComponent.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/World/Runtime/WorldScriptRegistry.h"
#include "Source/Object/PhysicsObjects.h"

REGISTER_WORLD_ACTOR( COrbitMarker, CGameObject )

void COrbitMarker::OnSpawn()
{
	Transform = AddComponent<CTransformComponent>();
}

void COrbitMarker::EnableSprite( const FColor32& InColor )
{
	Color = InColor;
	bDrawSprite = true;
}

void COrbitMarker::Tick( float32 DeltaTime )
{
	if ( SpinDegreesPerSecond == 0.0f )
	{
		return;
	}

	const FQuaternion Spin = FQuaternion::FromAxisAngle( FVector3::Forward, NMath::ToRadians( SpinDegreesPerSecond * DeltaTime ) ); // 今回の更新で加える回転。
	Transform->SetLocalRotation( ( Spin * Transform->GetLocalRotation() ).Normalized() );
}

void COrbitMarker::Draw( FDrawContext& CommandList )
{
	if ( !bDrawSprite )
	{
		return;
	}
	const FVector3 Position = Transform->GetWorldPosition(); // 親の回転を反映した中心。
	const int32 X = NSampleView::ToScreenX( Position.x ); // 画面上の横位置。
	const int32 Y = NSampleView::ToScreenY( Position.y ); // 画面上の縦位置。
	CommandList.Box( X - HalfSizePixels, Y - HalfSizePixels, X + HalfSizePixels, Y + HalfSizePixels, Color );
}

void COrbitMarker::InspectProperties( IPropertyInspector& Inspector )
{
	CGameObject::InspectProperties( Inspector );
	Inspector.Float( "Spin (deg/s)", SpinDegreesPerSecond );
}

void COrbitMarker::SetSpinDegreesPerSecond( float32 NewSpeed )
{
	SpinDegreesPerSecond = NewSpeed;
}
