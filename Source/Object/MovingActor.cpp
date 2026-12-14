// SPDX-License-Identifier: MIT
#include "MovingActor.h"
#include "Library/Framework/Component/TransformComponent.h"
#include "Library/Framework/World/Runtime/WorldScriptRegistry.h"

REGISTER_WORLD_ACTOR( CMovingActor, CGameObject )

void CMovingActor::Tick( float32 DeltaTime )
{
	if ( auto* Transform = GetComponent<CTransformComponent>() )
	{
		const float32 Previous = NMath::Sin( Phase ); // 他の部品が行った移動に今回の差分だけを加える。
		constexpr float32 Cycle = 2.0f * NMath::PI; // 短い周期で一度に複数周進む場合も角度を 1 周に収める。
		Phase = NMath::Fmod( Phase + DeltaTime * Cycle / Period, Cycle );
		Transform->SetLocalPosition( Transform->GetLocalPosition() + Offset * ( NMath::Sin( Phase ) - Previous ) );
	}
}
