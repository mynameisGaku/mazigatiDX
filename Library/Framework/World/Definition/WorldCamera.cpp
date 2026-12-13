// SPDX-License-Identifier: MIT
#include "WorldCamera.h"

bool FWorldCamera::IsValid() const
{
	return NMath::IsFinite( FovY ) && FovY >= NMath::ToRadians( 1.0f ) && FovY <= NMath::ToRadians( 179.0f ) && NMath::IsFinite( Near ) && NMath::IsFinite( Far ) && Near >= 0.001f && Far > Near && PostProcess.IsValid();
}

FCamera FWorldCamera::MakeCamera( const FTransform& World ) const
{
	FCamera View = FCamera::MakePerspective( World.Position, World.Position + World.GetForward(), FovY ); // 画面の縦横比は描画先で決める。
	View.Up = World.GetUp();
	View.Near = Near;
	View.Far = Far;
	return View;
}
