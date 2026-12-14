// SPDX-License-Identifier: MIT
#include "AssetTemplates.h"

#include "Library/DebugUI/Material/MaterialEditor.h"

#include "Library/Framework/AI/BehaviorTree/BehaviorTreeDefinition.h"
#include "Library/Framework/AI/Blackboard/BlackboardDefinition.h"
#include "Library/Framework/AI/StateMachine/StateMachineDefinition.h"
#include "Library/Framework/Asset/Data/SpriteSheet.h"
#include "Library/Framework/Asset/Model/ModelAnimationAsset.h"
#include "Library/Framework/Effect/Particle/ParticleEffect.h"
#include "Library/Framework/World/Definition/WorldDefinition.h"
#include "Library/Framework/World/Runtime/WorldPostProcess.h"
#include "Library/Framework/World/Mesh/EditMeshPrimitives.h"
#include "Library/Json/JsonObject.h"

bool NAssetTemplates::Build( EAssetBrowserKind Kind, FString& OutText )
{
	NlohmannJson Root; // 保存形式は各エディターと共通の定義から組み立てる。
	switch ( Kind )
	{
	case EAssetBrowserKind::World:
	{
		FWorldDefinition World; // 新しいワールド内で有効な番号を割り当てる。
		FWorldObject Floor; // 外部モデルがなくても配置の目安になる編集可能な床。
		Floor.Id = World.AllocateId();
		Floor.Name = "Floor";
		Floor.Mesh = NEditMesh::MakePlane( 8.0f, 8.0f );
		World.Objects.Add( Floor );
		NWorld::AddDefaultEnvironment( World );
		Root = World.ToJson();
		break;
	}
	case EAssetBrowserKind::Material:
		// マテリアル固有の形式とバージョンは専用エディターの保存と同じにする。
		OutText = NMaterialEditorUI::MakeInitialDefinition().ToJson();
		return !OutText.IsEmpty();
	case EAssetBrowserKind::Effect:
	{
		FParticleEffectDefinition Effect; // 既定の再生条件で粒子を出し続ける。
		FParticleEmitterDefinition Emitter; // 画像を用意せずプレビューできる粒子の発生源。
		Emitter.Name = "Emitter";
		Effect.Name = "NewEffect";
		Effect.Emitters.Add( Emitter );
		Root = Effect.ToJson();
		break;
	}
	case EAssetBrowserKind::Blackboard:
	{
		FBlackboardDefinition Blackboard; // 判断に使う値の一覧。
		FBlackboardKeyDefinition Ready; // 準備が終わったかを保持し、初期値は偽。
		Ready.Name = "IsReady";
		Ready.Type = EBlackboardKeyType::Bool;
		Blackboard.Keys.Add( Ready );
		Root = Blackboard.ToJson();
		break;
	}
	case EAssetBrowserKind::StateMachine:
	{
		FStateMachineDefinition Machine; // 開始時にそのまま待機できる状態遷移。
		FStateDef Idle; // 参照先と名前を合わせる最初の状態。
		Idle.Name = "Idle";
		Machine.Entry = Idle.Name;
		Machine.States.Add( Idle );
		Root = Machine.ToJson();
		break;
	}
	case EAssetBrowserKind::BehaviorTree:
	{
		FBehaviorTreeDefinition Tree; // アプリ固有の処理を登録せずに動かせる木。
		FBTNodeDef Selector; // 子を優先順に試す起点。
		Selector.Type = EBTNodeType::Selector;
		FBTNodeDef Wait; // 組み込みの待機処理。待ち時間は既定の 1 秒。
		Wait.Parent = Tree.Nodes.Add( Selector );
		Wait.Type = EBTNodeType::Task;
		Wait.Task.Do = "Wait";
		Tree.Nodes.Add( Wait );
		Root = Tree.ToJson();
		break;
	}
	case EAssetBrowserKind::SpriteSheet:
	{
		FSpriteSheetDefinition Sheet; // 画像は作成後に指定し、最初は全体を 1 コマとする。
		Sheet.Grids.Add( FSpriteSheetGrid() );
		Root = Sheet.ToJson();
		break;
	}
	case EAssetBrowserKind::ModelAnimation:
		// モデルと動作は作成後に専用エディターで選ぶ。
		Root = FModelAnimationDefinition().ToJson();
		break;
	default:
		OutText.Empty();
		return false;
	}
	OutText = NJson::FromJsonString( Root.dump( 2 ) + '\n' );
	return true;
}
