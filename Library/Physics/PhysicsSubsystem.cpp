#include "PhysicsSubsystem.h"

#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Draw/DrawScopes.h"
#include "Library/Framework/Scene/Scene.h"
#include "Library/Framework/World/Runtime/WorldView.h"
#include "Library/Physics/DebugDraw/PhysicsDebugView.h"
#include "Library/Physics/WorldPhysics.h"

REGISTER_SUBSYSTEM( CPhysicsSubsystem )

bool CPhysicsSubsystem::ShouldCreateSubsystem( CScene& Scene ) const
{
	return dynamic_cast<const IPhysicsScene*>( &Scene ) != nullptr;
}

void CPhysicsSubsystem::Initialize( FSubsystemCollection& Collection )
{
	const IPhysicsScene* PhysicsScene = dynamic_cast<const IPhysicsScene*>( GetScene() );
	const TResult<void> InitResult = Init( PhysicsScene->GetPhysicsSettings() );
	if ( InitResult.IsErr() )
	{
		LOG( LogPhysics, Error, "%s", *InitResult.UnwrapErr() );
	}
	// デバッグビュー（F4 / view Physics on）: 登録して、このシーンの描画に、物理の形の線を重ねる（オフのときは、何も描かない）
	NPhysicsDebugView::Register();
	GetScene()->AddSceneDraw( NPhysicsDebugView::SceneDrawName, [this]( FDrawContext& Draw )
	{
		// ワールド本体の描画後はカメラが戻っている。ゲームと自由視点のどちらも現在の投影を借り直す。
		FCamera Camera; // 2D の見本などワールドの表示がない場合は既存の線の変換を使う。
		if ( NPhysicsDebugView::IsEnabled() && NWorld::GetViewCamera( *GetScene(), Camera ) )
		{
			FCameraScope View( Draw, Camera ); // このシーンの輪郭だけに適用する。
			if ( View.IsPushed() )
			{
				Draw.Depth( FDepthState::Disabled() );
				Draw.UseLighting( false );
				NPhysicsDebugView::Draw( *this, Draw );
			}
			return;
		}
		NPhysicsDebugView::Draw( *this, Draw );
	} );
}

void CPhysicsSubsystem::Deinitialize()
{
	if ( GetScene() != nullptr )
	{
		GetScene()->RemoveSceneDraw( NPhysicsDebugView::SceneDrawName );
	}
	SimulatedColliders.Empty();
	Shutdown();
}

#pragma region VirtualDefaults

// 仮想関数は vtable 経由で呼ばれインライン展開できないので、ヘッダーではなくここで定義する

FPhysicsSettings IPhysicsScene::GetPhysicsSettings() const
{
	return FPhysicsSettings();
}

void CPhysicsSubsystem::Tick( float32 DeltaTime )
{
	Update( DeltaTime );

	// 物理のジョブと接触通知を終えた後、描画前にゲームスレッドで反映する。親子の登録順を崩さず空いた枠を詰める。
	int32 Count = 0; // 取り外されていない部品数。
	for ( CWorldColliderComponent* Collider : SimulatedColliders )
	{
		if ( Collider )
		{
			SimulatedColliders[Count] = Collider;
			Collider->SyncIndex = Count++;
			Collider->SyncTransform();
		}
	}
	SimulatedColliders.SetNum( Count );
}

bool CPhysicsSubsystem::IsTickable() const
{
	return IsInitialized();
}

ETickGroup CPhysicsSubsystem::GetTickGroup() const
{
	return ETickGroup::PostUpdate;
}

#pragma endregion
