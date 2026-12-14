// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Object/GameObject.h"
#include "Library/Math/Math.h"
#include "Library/Framework/Asset/AssetRef.h"
#include "SphereCollider.h"
#include "PhysicsObjects.generated.h"

class CTransformComponent;
struct FEditMesh;
struct FWorldObject;

namespace NSampleView
{
	constexpr float32 PixelsPerMeter = 50.0f; // 見本の画面上で 1 m を表す長さ。

	// 物理ワールドの X 座標を、左端からのピクセル数に換算する。
	int32 ToScreenX( float32 X );
	// 物理ワールドの Y 座標を、上端からのピクセル数に換算する。
	int32 ToScreenY( float32 Y );
	// 底が原点の基本形を中心に寄せ、通常実行でも使う色を設定する。
	void SetMesh( FWorldObject& Object, FEditMesh Mesh, float32 HalfHeight, const FColor32& Color );
}

// ワールドからも操作入力からも生成できる、一定時間で消えるボール。
GXCLASS( DisplayName="物理ボール" )
class CPhysicsBall : public CGameObject
{
	GXGENERATED_BODY()

public:
	// 通常実行で増やした球の通し番号を受け取る。ワールドの配置には引数なしの生成を使う。
	explicit CPhysicsBall( int32 InIndex );
	// 0 からの通し番号に合わせ、名前、配置、色と初期値を決める。
	static void Describe( FWorldObject& Object, int32 Index );
	// 姿勢を受け取る部品を作る。入力で生成した場合はその場で配置する。
	void OnSpawn() override;
	// 位置と親が確定した後に剛体を作る。物理が無効か生成できない場合は自身を破棄する。
	void StartPhysics( bool bInDrawSprite, const FColor32& InColor );
	// 剛体の動きを配置に反映し、寿命を過ぎた球や落下した球を消す。
	void Tick( float32 DeltaTime ) override;
	// 通常起動のときだけ画面に円を描く。
	void Draw( FDrawContext& CommandList ) override;

private:
	GXPROPERTY( DisplayName="球", Category="コリジョン" )
	FSphereCollider Collision; // 標準部品で動く球を作るための初期値。

	GXPROPERTY( DisplayName="スタティックメッシュ", Category="表示" )
	TAssetRef<CModel> Mesh; // 未指定の場合は配置済みの形状をそのまま使う。
	GXPROPERTY( Default=15, Min=0.01, Max=3600, DisplayName="寿命（秒）" )
	float32 Lifetime; // 生成してから消えるまでの秒数。
	int32 SpawnIndex = INDEX_NONE; // 入力で直接生成した球だけが持つ通し番号。
	FColor32 Color = FColor32::White; // 通常起動で描く円の色。
	bool bDrawSprite = false; // ワールド再生時はメッシュだけを描く。
	float32 Age = 0.0f; // 生成してからの経過秒数。
	CTransformComponent* Transform = nullptr; // 剛体の移動を保存と表示の両方に伝える。
};

// 床の当たり判定はワールド標準の箱を使い、通常起動では同じ範囲を矩形で描く。
class CPhysicsFloor : public CGameObject
{
public:
	// 通常のゲームで表示する矩形の中心と各辺の長さを設定する。
	void EnableSprite( const FVector3& InCenter, const FVector3& Size );
	// 矩形を設定済みのときだけ、画面の左上と右下を求めて床を描く。
	void Draw( FDrawContext& CommandList ) override;

private:
	FVector3 Center = FVector3::Zero; // 床の中心。
	FVector3 HalfExtents = FVector3::Zero; // 物理の箱の各辺の半分。未設定ならゼロ。
};
