#pragma once

#include "Library/Core/Collection/Map.h"
#include "Library/Core/Collection/Set.h"
#include "Library/Core/Interfaces/Physics/IPhysicsContacts.h"
#include "Library/Core/Interfaces/Tickable/ITickable.h"
#include "Library/Core/Types/Callable.h"
#include "Library/Core/Types/Utility.h"
#include "Library/Framework/Component/Component.h"
#include "Library/Framework/Subsystem/SceneSubsystem.h"
#include "Library/Framework/World/Runtime/WorldSpawner.h"
#include "Library/Math/Vector3.h"

class CPhysicsSubsystem;
class FRigidBody;

//=============================================================================
// ワールド（.gxworld）の当たり判定を、物理の剛体にする
//   Framework は Physics を知らないので、Collider 部品の設置は、Physics 側がレジストリに登録する。
//   シーンを作る側（アプリの起動のとき）に、1 回呼ぶ:
//
//   NPhysicsWorld::RegisterSpawners( FWorldSpawnerRegistry::Global() );
//
//   Collider 部品を持つオブジェクトは、NWorld::ResolveCollision（WorldCollision.h）が「付ける」と決めたときだけ、剛体になる
//   （オブジェクトごとの指定 > ワールドのタグ規則 > 既定）。形は Box / Sphere / Capsule / Mesh（モデルの三角形そのまま。静的な床・壁・地形用）。
//   Trigger なら、ぶつからず、重なりだけを知らせる剛体（センサー。動かない Kinematic で、眠らない: 中で止まった物も、出たことにならない。
//   Mesh のトリガーだけは静的のままで、動いている物しか検出できない）。
//   シーンが物理を持たない（IPhysicsScene でない）ときは、警告を出して付けない。
//
//   剛体のユーザーデータは、置き物（CGameObject*）。置き物が消えると、剛体も消える。
//   既定の剛体は設置位置に固定する。bSimulatePhysics の箱・球・カプセルは、物理更新後に剛体から置き物へ姿勢を戻す。
//
//   トリガーの重なり（コードから）:
//
//   CGameObject* Goal = Stage.FindFirst( "Goal" );
//   NPhysicsWorld::SetTriggerCallbacks( *Goal,
//       []( CGameObject& Trigger, FRigidBody& Other ) { /* Other が入った。Other.GetUserData() が、入ったものの持ち主 */ },
//       []( CGameObject& Trigger, FRigidBody& Other ) { /* 出た */ } );
//   - 入った・出たは、同じ物について 1 回ずつ（メッシュなど、1 組で何回も接触が起きる形でも）。物理を進める Tick の中（メインスレッド）で呼ばれるので、中で物を作る・消してもよい。
//   - 入っている最中に、相手が消えたときは、出た、は呼ばれない。
//   - 知らせるのは、重なった「動く物」だけ（静的な物どうし・トリガーどうしは、物理が知らせない）。
//=============================================================================

// 置き物に付く、剛体の持ち主（置き物が消えるとき、剛体を物理のワールドから外す）
class CWorldColliderComponent : public CComponent
{
public:
	using FTriggerCallback = TCallable<void( CGameObject& Trigger, FRigidBody& Other )>;

	// 剛体は物理ワールドが所有する。ずれは設置時の拡大を含む剛体中心までのベクトル。
	CWorldColliderComponent( CPhysicsSubsystem& InPhysics, FRigidBody* InBody, bool bInTrigger, const FVector3& InScaledOffset = FVector3::Zero );

	// 世代を含む番号から生存中の剛体を返す。物理側で先に取り除いた場合は空。
	FRigidBody* GetBody() const;
	// CCD の希望値を変更する。物理で動く剛体だけに適用し、固定中は設定を保持する。取り外し済みなら失敗する。
	bool SetUseCCD( bool bEnabled );
	// 固定中でも保存される CCD の希望値。実際の適用状態は剛体の IsContinuousCollisionEnabled で取得する。
	bool GetUseCCD() const;
	// 希望値が変わったとき所有者の設定にも伝える。空の関数で解除する。
	void SetOnUseCCDChanged( TCallable<void( bool )> Callback ) { OnUseCCDChanged = MoveTemp( Callback ); }
	FORCEINLINE bool IsTrigger() const { return bTrigger; }

	// トリガーの重なりの開始・終了を知らせる（空なら知らせない）。トリガーでなければ、呼ばれない
	void SetOnEnter( FTriggerCallback Callback ) { OnEnter = MoveTemp( Callback ); }
	void SetOnExit( FTriggerCallback Callback ) { OnExit = MoveTemp( Callback ); }
	FORCEINLINE const FTriggerCallback& GetOnEnter() const { return OnEnter; }
	FORCEINLINE const FTriggerCallback& GetOnExit() const { return OnExit; }

	// 動的な剛体だけをシーンの物理更新に登録する。
	void OnAttach() override;
	// 姿勢の同期を解除してから剛体を破棄する。
	void OnDetach() override;

private:
	friend class CPhysicsSubsystem;
	// 物理で動いた剛体から、中心のずれと親の姿勢を除いて所有者へ反映する。
	void SyncTransform();

	CPhysicsSubsystem* Physics = nullptr; // 部品の取り外しが終わるまでシーンが所有する。
	uint32 BodyKey; // 剛体の番号と世代。剛体の破棄後に同じ枠が再利用されても区別する。
	FVector3 ScaledOffset; // 設置時に焼き込んだ、所有者の原点から見た形の中心。
	int32 SyncIndex = INDEX_NONE; // 動的な剛体だけが使う姿勢同期の登録先。
	bool bTrigger = false;
	FTriggerCallback OnEnter;
	FTriggerCallback OnExit;
	TCallable<void( bool )> OnUseCCDChanged; // 保存用の設定を所有するクラスだけが登録する。
};

//=============================================================================
// CWorldTriggerSubsystem
//   物理のあるシーンの、トリガーの重なりを覚える。トリガーが 1 つでもあるときだけ、物理の接触の通知（剛体の組ごとの Begin / End）を受ける。
//   組の通知なので、複合形状やメッシュで接触する部位が複数あっても 1 回ずつで、剛体が眠っても出たことにならない。
//=============================================================================
class CWorldTriggerSubsystem : public CSceneSubsystem, public ITickable, public IPhysicsContactListener
{
public:
	bool ShouldCreateSubsystem( CScene& Scene ) const override;
	void Initialize( FSubsystemCollection& Collection ) override;
	void Deinitialize() override;

	void Tick( float32 DeltaTime ) override;
	bool IsTickable() const override;
	ETickGroup GetTickGroup() const override;

	// トリガーを登録する（設置が呼ぶ）。無くなったトリガーは、Tick が片付ける
	void Register( CWorldColliderComponent& Trigger );

	// いま、トリガーに重なっている物の数（確認・デバッグ用）
	int32 GetNumOverlaps( const CWorldColliderComponent& Trigger ) const;

	void OnBodyContactBegin( FRigidBody* BodyA, FRigidBody* BodyB, const FContactInfo& Info ) override;
	void OnBodyContactEnd( FRigidBody* BodyA, FRigidBody* BodyB ) override;

private:
	struct FTriggerState
	{
		CWorldColliderComponent* Component = nullptr;
		TSet<uint32> Overlaps;          // 重なっている物（剛体の識別子）
	};

	void HandleAdded( FRigidBody* TriggerBody, FRigidBody* Other );
	void HandleRemoved( FRigidBody* TriggerBody, FRigidBody* Other );

	CPhysicsSubsystem* Physics = nullptr;
	bool bListening = false;
	TMap<uint32, FTriggerState> Triggers;   // トリガーの剛体の識別子 -> 状態
};

namespace NPhysicsWorld
{
	// 物理で動く箱・球・カプセルを所有者に一つ付ける。無効な形状、既存部品、物理のないシーンでは空を返す。
	CWorldColliderComponent* CreateSimulatedCollider( CGameObject& Owner, const FWorldCollider& Spec, const FTransform& World, float32 Restitution = 0.0f );

	// "Collider" の設置を登録する
	void RegisterSpawners( FWorldSpawnerRegistry& Registry );

	// トリガーの重なりの開始・終了を知らせるコールバックを付ける。Trigger が、物理のあるシーンの、Trigger の Collider を持つ置き物でなければ false
	bool SetTriggerCallbacks( CGameObject& Trigger, CWorldColliderComponent::FTriggerCallback OnEnter, CWorldColliderComponent::FTriggerCallback OnExit = nullptr );
}
