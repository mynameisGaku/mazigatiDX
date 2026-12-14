// SPDX-License-Identifier: MIT
#include "MovingActor.h"
#include "Library/Framework/Component/TransformComponent.h"
#include "Library/Framework/World/Runtime/WorldScriptRegistry.h"

REGISTER_WORLD_ACTOR( CMovingActor, CGameObject )

void CMovingActor::Tick( float32 DeltaTime )
{
	if ( auto* Transform = GetComponent<CTransformComponent>() )
	{
		constexpr float32 Amplitude = 0.5f; // 上下に動く最大距離。
		const float32 Previous = NMath::Sin( Phase ); // 他の部品が行った移動に今回の差分だけを加える。
		Phase += DeltaTime * NMath::PI;
		if ( Phase >= 2.0f * NMath::PI )
		{
			Phase -= 2.0f * NMath::PI;
		}
		const float32 Distance = ( NMath::Sin( Phase ) - Previous ) * Amplitude; // 1 周期は 2 秒。
		Transform->SetLocalPosition( Transform->GetLocalPosition() + FVector3::Up * Distance );
	}
}
