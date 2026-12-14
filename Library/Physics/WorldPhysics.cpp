#include "WorldPhysics.h"


#include "Library/Core/Log/Log.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Core/Types/Utility.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Component/TransformComponent.h"
#include "Library/Framework/Object/GameObject.h"
#include "Library/Framework/Scene/Scene.h"
#include "Library/Framework/World/Runtime/WorldCollision.h"
#include "Library/Physics/PhysicsSubsystem.h"

REGISTER_SUBSYSTEM( CWorldTriggerSubsystem )

CWorldColliderComponent::CWorldColliderComponent( CPhysicsSubsystem& InPhysics, FRigidBody* InBody, bool bInTrigger, const FVector3& InScaledOffset )
	: Physics( &InPhysics ), BodyKey( InBody ? InBody->GetBodyID().GetIndexAndSequenceNumber() : PhysBodyID::cInvalidBodyID ), ScaledOffset( InScaledOffset ), bTrigger( bInTrigger )
{
}

FRigidBody* CWorldColliderComponent::GetBody() const
{
	return Physics ? Physics->FindBody( PhysBodyID( BodyKey ) ) : nullptr;
}

bool CWorldColliderComponent::SetUseCCD( bool bEnabled )
{
	GAME_THREAD_ONLY( false );
	auto* Body = GetBody(); // 破棄された物理ワールドへは変更を送らない。
	if ( !Body || IsPendingDestroy() || !GetOwner() )
	{
		return false;
	}
	const bool bPrevious = GetUseCCD(); // 固定中は実際の方式と希望値が異なる。
	if ( Body->GetBodyType() == EBodyType::Dynamic && !Body->SetContinuousCollision( bEnabled ) )
	{
		return false;
	}
	if ( auto* Spec = GetOwner()->GetData<FWorldCollider>() )
	{
		Spec->bContinuousCollision = bEnabled;
	}
	else if ( Body->IsContinuousCollisionEnabled() != bEnabled )
	{
		return false;
	}
	if ( bPrevious != bEnabled && OnUseCCDChanged )
	{
		const auto Notify = OnUseCCDChanged; // 通知内で解除されても呼び出し中の関数を保つ。
		Notify( bEnabled );
	}
	return true;
}

bool CWorldColliderComponent::GetUseCCD() const
{
	GAME_THREAD_ONLY( false );
	if ( const auto* Spec = GetOwner() ? GetOwner()->GetData<FWorldCollider>() : nullptr )
	{
		return Spec->bContinuousCollision;
	}
	const auto* Body = GetBody(); // ワールド定義を持たず直接部品を作った場合は実体から調べる。
	return Body && Body->IsContinuousCollisionEnabled();
}

void CWorldColliderComponent::OnAttach()
{
	const auto* Body = GetBody(); // トリガーや固定した床は毎フレーム参照しない。
	if ( Body && Body->GetBodyType() == EBodyType::Dynamic )
	{
		SyncIndex = Physics->SimulatedColliders.Add( this );
	}
}

void CWorldColliderComponent::OnDetach()
{
	if ( SyncIndex != INDEX_NONE )
	{
		Physics->SimulatedColliders[SyncIndex] = nullptr;
		SyncIndex = INDEX_NONE;
	}
	// 重なりの記録は、剛体がなくなったときにトリガー側が片付ける。
	if ( auto* Body = GetBody() )
	{
		Physics->DestroyBody( Body );
	}
	Physics = nullptr;
}

void CWorldColliderComponent::SyncTransform()
{
	const auto* Body = GetBody(); // 接触の通知中に破棄された剛体は除く。
	auto* Owner = GetOwner(); // 破棄を予約した物体は姿勢を書き戻さない。
	if ( !Body || !Owner || !Owner->IsAlive() || IsPendingDestroy() )
	{
		return;
	}
	auto* Transform = Owner->GetComponent<CTransformComponent>(); // 移動先の姿勢を持つ部品。
	if ( !Transform )
	{
		return;
	}
	const FTransform Pose = Body->GetTransform(); // 原点と当たり判定の中心が異なる場合は、回転後のずれを引く。
	FTransform Local( Pose.Position - Pose.Rotation.Rotate( ScaledOffset ), Pose.Rotation, Transform->GetLocalScale() ); // 親がなければワールド姿勢のまま使う。
	if ( const auto* Parent = Transform->FindParentTransform() )
	{
		const FTransform Base = Parent->GetWorldTransform(); // 親が動いていても、物理が決めたワールド姿勢を保つ。
		if ( Base.Scale.x == 0.0f || Base.Scale.y == 0.0f || Base.Scale.z == 0.0f )
		{
			return;
		}
		Local.Position = Base.InverseTransformPoint( Local.Position );
		Local.Rotation = ( Base.Rotation.Inverse() * Local.Rotation ).Normalized();
	}
	if ( !Local.Equals( Transform->GetLocalTransform() ) )
	{
		Transform->SetLocalTransform( Local );
	}
}

namespace
{
	constexpr float32 MinScale = 1.0e-4f;

	// 直接生成でも、形や姿勢に無限大や数でない値を渡さない。
	bool IsFiniteVector( const FVector3& Value )
	{
		return NMath::IsFinite( Value.x ) && NMath::IsFinite( Value.y ) && NMath::IsFinite( Value.z );
	}

	CWorldTriggerSubsystem* GetTriggers( CScene& Scene ) { return Scene.GetSubsystem<CWorldTriggerSubsystem>(); }

	// 部品の追加で配置情報が移動するため、生成成功後に取得し直して判定の出所を残す。
	void MarkPlacedCollider( CGameObject& Object )
	{
		if ( auto* Ref = Object.GetData<FWorldObjectRef>() )
		{
			Ref->bColliderFromPlacement = true;
		}
	}

	void SpawnCollider( FWorldSpawnContext& Context )
	{
		if ( !Context.Definition.Collider.IsSet() )
		{
			return;
		}
		const FWorldCollider& Spec = Context.Definition.Collider.GetValue();
		// クラスが用意した剛体に、メッシュ配置時の固定形状を二重に付けない。明示した動的な形状だけは優先する。
		if ( Context.Object.HasData<FWorldCollider>() && !Spec.bSimulatePhysics )
		{
			return;
		}

		const FWorldCollisionDecision Decision = NWorld::ResolveCollision( Context.World.Settings, Context.Definition );
		if ( !Decision.bEnabled )
		{
			return;
		}

		if ( Context.Object.GetComponent<CWorldColliderComponent>() )
		{
			Context.Warn( "the actor already has a collider; the second body was not created" );
			return;
		}
		if ( Spec.bSimulatePhysics )
		{
			if ( NPhysicsWorld::CreateSimulatedCollider( Context.Object, Spec, Context.WorldTransform ) )
			{
				MarkPlacedCollider( Context.Object );
			}
			else
			{
				Context.Warn( "a simulated collider needs a physics scene and a valid non-trigger box, sphere or capsule" );
			}
			return;
		}

		CPhysicsSubsystem* Physics = Context.Scene.GetSubsystem<CPhysicsSubsystem>();
		if ( Physics == nullptr )
		{
			Context.Warn( "the collider was not placed: the scene has no physics (derive the scene from IPhysicsScene)" );
			return;
		}

		// 大きさは、剛体の形に焼き込まれる。負の拡大は絶対値で、0 に近い拡大は作れない
		const FTransform& World = Context.WorldTransform;
		const FVector3 Scale( NMath::Abs( World.Scale.x ), NMath::Abs( World.Scale.y ), NMath::Abs( World.Scale.z ) );
		if ( Scale.x < MinScale || Scale.y < MinScale || Scale.z < MinScale )
		{
			Context.Warn( "the collider was not placed: the object's scale has a component that is (almost) 0" );
			return;
		}

		FCollisionShape Shape;
		FVector3 BodyPosition = World.TransformPoint( Spec.Offset );
		switch ( Spec.Shape )
		{
		case EWorldColliderShape::Box:
			Shape = FCollisionShape::Box( Spec.Size * 0.5f );
			break;
		case EWorldColliderShape::Sphere:
			Shape = FCollisionShape::Sphere( Spec.Radius );
			break;
		case EWorldColliderShape::Capsule:
			Shape = FCollisionShape::Capsule( NMath::Max( ( Spec.Height - Spec.Radius * 2.0f ) * 0.5f, 1.0e-3f ), Spec.Radius );
			break;
		case EWorldColliderShape::Mesh:
		{
			// 三角形そのまま（モデル・編集メッシュの座標のまま。ずれ（Offset）は使わない）
			BodyPosition = World.Position;
			TArray<FVector3> Vertices;
			TArray<uint32> Indices;
			if ( NWorld::UsesEditMeshCollider( Context.Definition ) )
			{
				// オブジェクト自身の Mesh 部品（編集メッシュ）
				const FEditMesh& EditMesh = Context.Definition.Mesh.GetValue();
				Vertices = EditMesh.Vertices;
				Indices = EditMesh.BuildTriangles();
				if ( Indices.IsEmpty() )
				{
					Context.Warn( "the mesh collider's Mesh component has no usable faces" );
					return;
				}
			}
			else
			{
				const FString MeshPath = NWorld::GetColliderMeshPath( Context.Definition );
				if ( MeshPath.IsEmpty() )
				{
					Context.Warn( "the mesh collider was not placed: it has no triangles to use (add a Mesh or Model component, or set the collider's Mesh file)" );
					return;
				}
				if ( Context.Assets == nullptr )
				{
					Context.Warn( "the mesh collider '" + MeshPath + "' was not placed: the asset manager is not running" );
					return;
				}
				const TSharedPtr<CModel> Model = Context.Assets->LoadModel( MeshPath );
				if ( !Model.IsValid() )
				{
					Context.Warn( "the mesh collider's model '" + MeshPath + "' could not be loaded" );
					return;
				}
				if ( !Model->GetCollisionMesh( Vertices, Indices ) )
				{
					Context.Warn( "the mesh collider's model '" + MeshPath + "' has no triangles" );
					return;
				}
			}
			const TResult<FCollisionShape> MeshShape = FCollisionShape::Mesh( TArrayView<const FVector3>( Vertices.GetData(), Vertices.Num() ), TArrayView<const uint32>( Indices.GetData(), Indices.Num() ) );
			if ( MeshShape.IsErr() )
			{
				Context.Warn( "the mesh collider's shape could not be made: " + MeshShape.UnwrapErr() );
				return;
			}
			Shape = MeshShape.Unwrap();
			break;
		}
		}
		if ( !Shape.IsValid() )
		{
			Context.Warn( "the collider's shape could not be made" );
			return;
		}

		// トリガーは、動かない運動体（Kinematic）にして、眠らせない。静的な剛体のままだと、物理は眠った（止まった）物を検出しないので、
		// 中で止まった物が「出た」ことになり、また動くと「入った」になってしまう。
		// 眠らせないのは念のため（この版の Jolt では、眠らせても、検出は変わらなかった）。
		// メッシュは、運動体にすると質量が決まらない（Jolt が受け付けない）ので、トリガーでも静的のまま（止まった物は検出できない。検証が警告する）
		const bool bKinematicTrigger = Spec.bTrigger && Spec.Shape != EWorldColliderShape::Mesh;
		FRigidBodySettings Settings;
		Settings.bIsSensor = Spec.bTrigger;
		Settings.bAllowSleeping = !bKinematicTrigger;
		const FTransform BodyTransform( BodyPosition, World.Rotation, Scale );
		FRigidBody* Body = Physics->CreateBody( Shape, bKinematicTrigger ? EBodyType::Kinematic : EBodyType::Static, BodyTransform, Settings );
		if ( Body == nullptr )
		{
			Context.Warn( "the physics world could not create the collider's body" );
			return;
		}
		Body->SetUserData( &Context.Object );
		Context.Object.AddData( Spec );
		CWorldColliderComponent* Component = Context.Object.AddComponent<CWorldColliderComponent>( *Physics, Body, Spec.bTrigger );
		MarkPlacedCollider( Context.Object );
		if ( Spec.bTrigger )
		{
			if ( CWorldTriggerSubsystem* Triggers = GetTriggers( Context.Scene ) )
			{
				Triggers->Register( *Component );
			}
		}
	}
}

//=============================================================================
// CWorldTriggerSubsystem
//=============================================================================
bool CWorldTriggerSubsystem::ShouldCreateSubsystem( CScene& Scene ) const
{
	return dynamic_cast<const IPhysicsScene*>( &Scene ) != nullptr;
}

void CWorldTriggerSubsystem::Initialize( FSubsystemCollection& Collection )
{
	Physics = Collection.InitializeDependency<CPhysicsSubsystem>();
}

void CWorldTriggerSubsystem::Deinitialize()
{
	if ( Physics != nullptr && bListening )
	{
		Physics->RemoveContactListener( this );
	}
	bListening = false;
	Triggers.Empty();
	Physics = nullptr;
}

bool CWorldTriggerSubsystem::IsTickable() const
{
	return Physics != nullptr && !Triggers.IsEmpty();
}

ETickGroup CWorldTriggerSubsystem::GetTickGroup() const
{
	return ETickGroup::PostUpdate;
}

void CWorldTriggerSubsystem::Tick( float32 )
{
	// 無くなった剛体の記録を捨てる。物理は、剛体が消えるときに「出た」を知らせないので、捨てないと溜まり、重なりの数が合わなくなる
	TArray<uint32> GoneTriggers;
	for ( auto& Pair : Triggers )
	{
		if ( Physics->FindBody( PhysBodyID( Pair.Key ) ) == nullptr )
		{
			GoneTriggers.Add( Pair.Key );
			continue;
		}
		TArray<uint32> GoneOthers;
		for ( const uint32 Overlap : Pair.Value.Overlaps )
		{
			if ( Physics->FindBody( PhysBodyID( Overlap ) ) == nullptr )
			{
				GoneOthers.Add( Overlap );
			}
		}
		for ( const uint32 Key : GoneOthers )
		{
			Pair.Value.Overlaps.Remove( Key );
		}
	}
	for ( const uint32 Key : GoneTriggers )
	{
		Triggers.Remove( Key );
	}
}

void CWorldTriggerSubsystem::Register( CWorldColliderComponent& Trigger )
{
	if ( Physics == nullptr || Trigger.GetBody() == nullptr )
	{
		return;
	}
	FTriggerState& State = Triggers.FindOrAdd( Trigger.GetBody()->GetBodyID().GetIndexAndSequenceNumber() );
	State.Component = &Trigger;
	if ( !bListening )
	{
		Physics->AddContactListener( this );
		bListening = true;
	}
}

int32 CWorldTriggerSubsystem::GetNumOverlaps( const CWorldColliderComponent& Trigger ) const
{
	if ( Trigger.GetBody() == nullptr )
	{
		return 0;
	}
	const FTriggerState* State = Triggers.Find( Trigger.GetBody()->GetBodyID().GetIndexAndSequenceNumber() );
	return State != nullptr ? State->Overlaps.Num() : 0;
}

void CWorldTriggerSubsystem::OnBodyContactBegin( FRigidBody* BodyA, FRigidBody* BodyB, const FContactInfo& )
{
	HandleAdded( BodyA, BodyB );
	HandleAdded( BodyB, BodyA );
}

void CWorldTriggerSubsystem::OnBodyContactEnd( FRigidBody* BodyA, FRigidBody* BodyB )
{
	HandleRemoved( BodyA, BodyB );
	HandleRemoved( BodyB, BodyA );
}

void CWorldTriggerSubsystem::HandleAdded( FRigidBody* TriggerBody, FRigidBody* Other )
{
	FTriggerState* State = Triggers.Find( TriggerBody->GetBodyID().GetIndexAndSequenceNumber() );
	if ( State == nullptr || State->Component == nullptr )
	{
		return;
	}
	if ( !State->Overlaps.Add( Other->GetBodyID().GetIndexAndSequenceNumber() ) )
	{
		return;
	}

	// コールバックの中で、物を作る・消してもよいように、必要なものを取り出してから呼ぶ（State はもう使わない）
	CWorldColliderComponent* Component = State->Component;
	const CWorldColliderComponent::FTriggerCallback Callback = Component->GetOnEnter();
	CGameObject* Owner = Component->GetOwner();
	if ( Callback && Owner != nullptr )
	{
		Callback( *Owner, *Other );
	}
}

void CWorldTriggerSubsystem::HandleRemoved( FRigidBody* TriggerBody, FRigidBody* Other )
{
	FTriggerState* State = Triggers.Find( TriggerBody->GetBodyID().GetIndexAndSequenceNumber() );
	if ( State == nullptr || State->Component == nullptr )
	{
		return;
	}
	if ( State->Overlaps.Remove( Other->GetBodyID().GetIndexAndSequenceNumber() ) == 0 )
	{
		return;
	}

	CWorldColliderComponent* Component = State->Component;
	const CWorldColliderComponent::FTriggerCallback Callback = Component->GetOnExit();
	CGameObject* Owner = Component->GetOwner();
	if ( Callback && Owner != nullptr )
	{
		Callback( *Owner, *Other );
	}
}

//=============================================================================
// 公開の関数
//=============================================================================
CWorldColliderComponent* NPhysicsWorld::CreateSimulatedCollider( CGameObject& Owner, const FWorldCollider& Spec, const FTransform& World, float32 Restitution )
{
	GAME_THREAD_ONLY( nullptr );
	if ( !Spec.bSimulatePhysics || Spec.bTrigger || !Owner.IsAlive() || !Owner.GetScene() || Owner.GetComponent<CWorldColliderComponent>() || !Owner.GetComponent<CTransformComponent>() )
	{
		return nullptr;
	}
	auto* Physics = Owner.GetScene()->GetSubsystem<CPhysicsSubsystem>(); // 物理を有効にしたシーンだけに剛体を作る。
	const FVector3 Scale( NMath::Abs( World.Scale.x ), NMath::Abs( World.Scale.y ), NMath::Abs( World.Scale.z ) ); // 反転は形状の半径を負にしない。
	if ( !Physics || !IsFiniteVector( Scale ) || Scale.x < MinScale || Scale.y < MinScale || Scale.z < MinScale || !NMath::IsFinite( Restitution ) || Restitution < 0.0f || Restitution > 1.0f )
	{
		return nullptr;
	}
	if ( !IsFiniteVector( World.TransformPoint( Spec.Offset ) ) || !NMath::IsFinite( World.Rotation.LengthSquared() ) || World.Rotation.LengthSquared() <= 0.0f )
	{
		return nullptr;
	}

	// 球とカプセルは、非一様な拡大をエディターの当たり判定表示と同じ半径に換算する。
	FCollisionShape Shape; // 拡大を含む形を作るため、生成時の姿勢には拡大を二重に渡さない。
	switch ( Spec.Shape )
	{
	case EWorldColliderShape::Box:
		if ( !IsFiniteVector( Spec.Size * Scale ) || Spec.Size.x <= 0 || Spec.Size.y <= 0 || Spec.Size.z <= 0 )
		{
			return nullptr;
		}
		Shape = FCollisionShape::Box( Spec.Size * Scale * 0.5f );
		break;
	case EWorldColliderShape::Sphere:
		if ( !NMath::IsFinite( Spec.Radius * NMath::Max( Scale.x, Scale.y, Scale.z ) ) || Spec.Radius <= 0 )
		{
			return nullptr;
		}
		Shape = FCollisionShape::Sphere( Spec.Radius * NMath::Max( Scale.x, Scale.y, Scale.z ) );
		break;
	case EWorldColliderShape::Capsule:
	{
		if ( !NMath::IsFinite( Spec.Radius * NMath::Max( Scale.x, Scale.z ) ) || !NMath::IsFinite( Spec.Height * Scale.y ) || Spec.Radius <= 0 || Spec.Height < 2.0f * Spec.Radius )
		{
			return nullptr;
		}
		const float32 HalfCylinder = NMath::Max( ( Spec.Height - Spec.Radius * 2.0f ) * 0.5f, 1.0e-3f ); // 両端の半球を除いた筒の半分。
		Shape = FCollisionShape::Capsule( HalfCylinder * Scale.y, Spec.Radius * NMath::Max( Scale.x, Scale.z ) );
		break;
	}
	default:
		return nullptr;
	}

	FRigidBodySettings Settings; // 剛体の生成後もコライダーから CCD を変更できる。
	Settings.bContinuousCollision = Spec.bContinuousCollision;
	Settings.Restitution = Restitution;
	const FTransform Pose( World.TransformPoint( Spec.Offset ), World.Rotation ); // 所有者の原点ではなく形状の中心。
	auto* Body = Physics->CreateBody( Shape, EBodyType::Dynamic, Pose, Settings ); // 寿命は追加する部品が管理する。
	if ( !Body )
	{
		return nullptr;
	}
	Body->SetUserData( &Owner );
	const FVector3 Offset = World.Scale * Spec.Offset; // 所有者の原点へ戻すときは、反転を含む元の拡大でずれを取り除く。
	Owner.AddData( Spec );
	return Owner.AddComponent<CWorldColliderComponent>( *Physics, Body, false, Offset );
}

void NPhysicsWorld::RegisterSpawners( FWorldSpawnerRegistry& Registry )
{
	Registry.Add( "Collider", SpawnCollider );
}

bool NPhysicsWorld::SetTriggerCallbacks( CGameObject& Trigger, CWorldColliderComponent::FTriggerCallback OnEnter, CWorldColliderComponent::FTriggerCallback OnExit )
{
	CWorldColliderComponent* Component = Trigger.GetComponent<CWorldColliderComponent>();
	if ( Component == nullptr || !Component->IsTrigger() )
	{
		return false;
	}
	Component->SetOnEnter( MoveTemp( OnEnter ) );
	Component->SetOnExit( MoveTemp( OnExit ) );
	return true;
}
