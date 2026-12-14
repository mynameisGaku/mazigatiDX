// SPDX-License-Identifier: MIT
#include "PhysicsObjects.h"

#include "Library/Core/Interfaces/Platform/IPlatform.h"
#include "Library/Core/Log/Log.h"
#include "Library/Framework/Component/TransformComponent.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Scene/Scene.h"
#include "Library/Framework/World/Mesh/EditMeshPrimitives.h"
#include "Library/Framework/World/Runtime/WorldScriptRegistry.h"
#include "Library/Framework/Animation/ModelAnimator.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Render/Mesh/MeshRender.h"
#include "Library/Framework/World/Runtime/WorldCollision.h"
#include "Library/Framework/World/Runtime/WorldProperty.h"
#include "Library/Physics/WorldPhysics.h"

DEFINE_LOG_CATEGORY_STATIC( LogPhysicsObjects, Log )
REGISTER_WORLD_ACTOR( CPhysicsBall, CGameObject )
REGISTER_WORLD_ACTOR( CPhysicsFloor, CGameObject )

namespace
{
	constexpr float32 KillY = -5.0f; // 物理ワールドより下へ落ちたときに消す高さ。
}

int32 NSampleView::ToScreenX( float32 X )
{
	return static_cast<int32>( X * PixelsPerMeter );
}

int32 NSampleView::ToScreenY( float32 Y )
{
	const IPlatform* Platform = GetAppSubsystem<IPlatform>(); // 使用中の画面を持つ実行環境。
	const int32 ScreenHeight = Platform ? Platform->GetScreenHeight() : 0; // Y 軸の向きを変換する基準。
	return ScreenHeight - static_cast<int32>( Y * PixelsPerMeter );
}

#if !defined( MAZIGATI_LIVE_CLASS_DLL )
// 配置データの配列と剛体は、コードを差し替えても残るゲーム本体で管理する。
void NSampleView::SetMesh( FWorldObject& Object, FEditMesh Mesh, float32 HalfHeight, const FColor32& Color )
{
	for ( FVector3& Vertex : Mesh.Vertices )
	{
		Vertex.y -= HalfHeight;
	}
	FEditMeshMaterial Material; // 基本形の全ての面が 0 番の材質を参照する。
	Material.Color = Color;
	Mesh.Materials.Add( Material );
	Object.Mesh = MoveTemp( Mesh );
}

namespace
{
	const FColor32 BallColors[] = { FColor32::Red, FColor32::Green, FColor32::Blue, FColor32::Yellow }; // 生成順に繰り返す色。

	// 同じ番号の球は、ファイルの生成時もゲーム中も同じ半径になる。
	float32 BallRadius( int32 Index )
	{
		return 0.3f + 0.1f * static_cast<float32>( Index % 4 );
	}
}

CPhysicsBall::CPhysicsBall( int32 InIndex ) : CPhysicsBall()
{
	SpawnIndex = InIndex;
}

void CPhysicsBall::Describe( FWorldObject& Object, int32 Index )
{
	const float32 X = 4.0f + static_cast<float32>( ( Index * 7 ) % 18 ); // 乱数に依存しない初期位置。
	const float32 Size = BallRadius( Index ); // 物理の半径と表示の半径を合わせる。
	Object.Name = FString::Printf( "Ball%d", Index + 1 );
	Object.Transform.Position = FVector3( X, 13.0f, 0.0f );
	Object.SetClassProp( Object.ActorClass, FWorldProp::MakeFloat( "Collision.Radius", Size ) );
	NSampleView::SetMesh( Object, NEditMesh::MakeSphere( Size ), Size, BallColors[Index % 4] );
}

void CPhysicsBall::OnSpawn()
{
	Transform = AddComponent<CTransformComponent>();
	if ( SpawnIndex != INDEX_NONE )
	{
		FWorldObject Placement; // 直接生成された球にも保存用の初期配置を持たせる。
		Placement.ActorClass = CWorldScriptRegistry::FindActorName( typeid( CPhysicsBall ) );
		Describe( Placement, SpawnIndex );
		SetName( Placement.Name );
		Transform->SetLocalTransform( Placement.Transform.ToTransform() );
		Collision.Radius = BallRadius( SpawnIndex );
		AddData( Placement );
	}

	FWorldCollider Sphere; // 派生クラスにも引き継ぐ既定の部品。静的な判定を重ねて作らない。
	Sphere.Shape = EWorldColliderShape::Sphere;
	Sphere.Radius = Collision.Radius;
	Sphere.bSimulatePhysics = true;
	Sphere.bContinuousCollision = Collision.bContinuousCollision;
	AddData( Sphere );
	if ( SpawnIndex != INDEX_NONE )
	{
		StartPhysics( true, BallColors[SpawnIndex % 4] );
	}
}

void CPhysicsBall::StartPhysics( bool bInDrawSprite, const FColor32& InColor )
{
	bDrawSprite = bInDrawSprite;
	Color = InColor;
	const auto* Ref = GetData<FWorldObjectRef>(); // 親子関係と姿勢の設定が済んだ配置元。
	const auto Definition = Ref ? Ref->World : TSharedPtr<FWorldDefinition>(); // 部品追加の前に配置元を確保する。
	const auto* Placement = Ref ? Ref->Get() : nullptr; // 入力から直接作った場合は未設定。
	const bool bUseClassCollider = !( Placement && Placement->Collider && Placement->Collider->bSimulatePhysics ); // 配置で指定した動的部品が優先される。
	if ( !bInDrawSprite && !Mesh.IsEmpty() )
	{
		// メッシュを参照するだけのプロパティは描画しない。このクラスは選択したモデルを表示に使う。
		auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // 既存のモデルキャッシュを共有する。
		const auto Model = Assets ? Mesh.Load( *Assets ) : TSharedPtr<CModel>(); // 読み込めないときは元の形状を維持する。
		if ( Model )
		{
			FModelAnimator Display( Model->CreateInstance() ); // 位置やアニメーションは配置ごとの実体に持たせる。
			if ( Display.Instance )
			{
				Display.AddClipsFrom( Model );
				RemoveData<FMeshRenderer>();
				GetOrAddData<FModelAnimator>() = MoveTemp( Display );
				// 部品の追加で配置情報のアドレスが変わることがあるので取得し直す。
				if ( auto* Placed = GetData<FWorldObjectRef>() )
				{
					Placed->bModelFromClass = true;
				}
			}
		}
	}
	if ( Placement )
	{
		// 別の判定を使っていても、再保存後に継承した球へ戻せるよう旧値を移す。派生クラス独自の Radius は対象外。
		const auto* Type = NGXReflection::FindType( typeid( *this ) ); // 派生クラスとその基底の宣言をたどる。
		if ( const auto* Legacy = NWorldProperty::FindLegacyActorProperty( *Placement, Type, "Radius", "Collision.Radius" ) )
		{
			FWorldProp Value = *Legacy; // エディターと同じく整数表記の半径も受け取る。
			if ( NWorldProperty::Normalize( Value, EWorldPropType::Float, 0.01, 100.0 ) )
			{
				Collision.Radius = static_cast<float32>( Value.FloatValue );
			}
		}
	}
	if ( !bUseClassCollider || GetComponent<CWorldColliderComponent>() || ( Placement && !NWorld::ResolveCollision( Definition->Settings, *Placement, true ).bEnabled ) )
	{
		return;
	}
	FWorldCollider Sphere = *GetData<FWorldCollider>(); // 部品の追加で格納先が動いても参照を残さない。
	Sphere.Radius = Collision.Radius;
	if ( auto* Part = NPhysicsWorld::CreateSimulatedCollider( *this, Sphere, Transform->GetWorldTransform(), 0.6f ) )
	{
		// 所有者と部品は本体に残る。変更時に同期すれば、更新の差し替え中や一時停止中も正しい設定を保存できる。
		Part->SetOnUseCCDChanged( [this]( bool bEnabled ) { Collision.bContinuousCollision = bEnabled; } );
	}
	else
	{
		LOG( LogPhysicsObjects, Error, "%s could not create its sphere collider.", *GetDebugName() );
		Destroy();
	}
}
#endif

void CPhysicsBall::Tick( float32 DeltaTime )
{
	Age += DeltaTime;
	if ( Age >= Lifetime || Transform->GetWorldTransform().Position.y < KillY )
	{
		Destroy();
	}
}

void CPhysicsBall::Draw( FDrawContext& CommandList )
{
	if ( !bDrawSprite )
	{
		return;
	}
	const FVector3 Position = Transform->GetWorldTransform().Position; // 物理更新で同期した中心。
	CommandList.Circle( NSampleView::ToScreenX( Position.x ), NSampleView::ToScreenY( Position.y ), static_cast<int32>( Collision.Radius * NSampleView::PixelsPerMeter ), Color );
}

void CPhysicsFloor::EnableSprite( const FVector3& InCenter, const FVector3& Size )
{
	Center = InCenter;
	HalfExtents = Size * 0.5f;
}

void CPhysicsFloor::Draw( FDrawContext& CommandList )
{
	if ( HalfExtents.x > 0.0f )
	{
		CommandList.Box( NSampleView::ToScreenX( Center.x - HalfExtents.x ), NSampleView::ToScreenY( Center.y + HalfExtents.y ), NSampleView::ToScreenX( Center.x + HalfExtents.x ), NSampleView::ToScreenY( Center.y - HalfExtents.y ), FColor32::Gray );
	}
}
