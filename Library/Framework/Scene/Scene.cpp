#include "Scene.h"
#include "Library/Core/Interfaces/Platform/IPlatform.h"
#include "Library/Framework/Render/Extensions/RenderPassSubsystem.h"
#include "Library/Framework/Render/Scene/SceneRenderer.h"
#include "Library/Core/Interfaces/Render/IDrawExecutor.h"

#include "Library/Core/Interfaces/Job/IJobSystem.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Profiler/ProfilerScope.h"
#include "Library/Core/Types/Utility.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/Scene/Rendering/SceneObjectDrawPass.h"
#include "Library/Framework/Ecs/BuiltinSystems.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/LiveCoding/LiveGameClass.h"
#include "Library/Framework/LiveCoding/LiveGameClassSubsystem.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneView.h"
#include "Library/Framework/Scene/SceneManager.h"
#include "Library/Framework/Subsystem/SceneSubsystem.h"

CScene::CScene()
{
	NEcs::RegisterBuiltinSystems( Systems );
}

CScene::~CScene()
{
	// Exit されずに破棄された場合も、ビューの記録元を外し、オブジェクト -> サブシステムの順で片付ける
	ObjectDrawPass.Reset();
	DestroyAllObjects();
	Subsystems.Deinitialize();
}

IDrawExecutor* CScene::GetDrawExecutor() const
{
	return DrawExecutorOverride != nullptr ? DrawExecutorOverride : GetAppSubsystem<IDrawExecutor>();
}

#pragma region Objects

void CScene::AddObject( const TSharedPtr<CGameObject>& Object )
{
	Object->Scene = this;
	Object->Id = NextObjectId++;
	Object->EntitySlot = EcsWorld.CreateEntity( Object.Get(), Object->Id, Object->bTickEnabled, Object->bVisible );
	Objects.Add( Object );
	bDrawOrderDirty = true;
	Object->NotifySceneAssigned();   // コンストラクタで付けたコンポーネントを、シーンのデータへ移す

	Object->OnSpawn();
	LOG( LogGameObject, Verbose, "Spawned %s in '%s' (%d object(s))", *Object->GetDebugName(), *GetName(), Objects.Num() );
}

TSharedPtr<CGameObject> CScene::FindObjectByName( const FString& Name ) const
{
	for ( const TSharedPtr<CGameObject>& Object : Objects )
	{
		if ( Object->IsAlive() && Object->GetName() == Name )
		{
			return Object;
		}
	}
	LOG( LogScene, Verbose, "FindObjectByName: no live object named '%s' in '%s'", *Name, *GetName() );
	return nullptr;
}

TSharedPtr<CGameObject> CScene::FindObjectById( uint64 Id ) const
{
	for ( const TSharedPtr<CGameObject>& Object : Objects )
	{
		if ( Object->IsAlive() && Object->GetId() == Id )
		{
			return Object;
		}
	}
	LOG( LogScene, Verbose, "FindObjectById: no live object #%llu in '%s'", static_cast<unsigned long long>( Id ), *GetName() );
	return nullptr;
}

TArray<CGameObject*> CScene::GetRootObjects() const
{
	TArray<CGameObject*> Roots;
	for ( const TSharedPtr<CGameObject>& Object : Objects )
	{
		if ( Object->GetParent() == nullptr )
		{
			Roots.Add( Object.Get() );
		}
	}
	return Roots;
}

void CScene::DestroyAllObjects()
{
	if ( !Objects.IsEmpty() )
	{
		LOG( LogGameObject, Verbose, "Destroying all %d object(s) in '%s'", Objects.Num(), *GetName() );
	}

	// OnDestroy の中で新たに生成されたものも破棄する
	while ( !Objects.IsEmpty() )
	{
		TArray<TSharedPtr<CGameObject>> Removing = MoveTemp( Objects );
		Objects.Reset();
		for ( const TSharedPtr<CGameObject>& Object : Removing )
		{
			Object->Destroy();
			NotifyDestroy( *Object );
		}
		// 全員の OnDestroy が終わってから親子関係とコンポーネントを外す
		for ( const TSharedPtr<CGameObject>& Object : Removing )
		{
			Object->DetachAll();
			Object->Scene = nullptr;
		}
	}
	DrawList.Reset();
	bDrawOrderDirty = false;
}

void CScene::RemoveDestroyedObjects()
{
	// OnDestroy の中で別のオブジェクトが Destroy / SpawnObject されることがあるので、
	// 新しく OnDestroy を呼んだものが無くなるまでインデックスで走査する
	bool bNotified = true;
	while ( bNotified )
	{
		bNotified = false;
		for ( int32 i = 0; i < Objects.Num(); ++i )
		{
			CGameObject& Object = *Objects[i];
			if ( Object.IsPendingDestroy() && !Object.bDestroyNotified )
			{
				NotifyDestroy( Object );
				bNotified = true;
			}
		}
	}

	// 全員の OnDestroy が終わってから親子関係とコンポーネントを外す（OnDestroy から親を参照できるように）
	for ( int32 i = 0; i < Objects.Num(); ++i )
	{
		if ( Objects[i]->IsPendingDestroy() )
		{
			Objects[i]->DetachAll();
		}
	}

	const int32 NumRemoved = Objects.RemoveAll( []( const TSharedPtr<CGameObject>& Object )
	{
		if ( !Object->IsPendingDestroy() )
		{
			return false;
		}
		Object->Scene = nullptr;
		return true;
	} );
	if ( NumRemoved > 0 )
	{
		bDrawOrderDirty = true;
	}
}

void CScene::NotifyDestroy( CGameObject& Object )
{
	if ( Object.bDestroyNotified )
	{
		return;
	}
	Object.bDestroyNotified = true;
	LOG( LogGameObject, Verbose, "Destroying %s in '%s'", *Object.GetDebugName(), *GetName() );
	Object.OnDestroy();
}

void CScene::RebuildDrawList()
{
	DrawList.Reset();
	DrawList.Reserve( Objects.Num() );
	for ( const TSharedPtr<CGameObject>& Object : Objects )
	{
		DrawList.Add( Object.Get() );
	}

	// 安定ソートなので同じ DrawOrder なら生成順
	DrawList.StableSort( []( const CGameObject* A, const CGameObject* B ) { return A->GetDrawOrder() < B->GetDrawOrder(); } );
	bDrawOrderDirty = false;
}

#pragma endregion

#pragma region Lifecycle

void CScene::Enter( ISceneManager* InSceneManager )
{
	SceneManager = InSceneManager;
	ElapsedTime = 0.0;
	Subsystems.SetLabel( GetName() );
	Subsystems.Initialize<CSceneSubsystem>( *this );
	OnEnter();
	LOG( LogScene, Verbose, "'%s' entered: %d object(s) after OnEnter", *GetName(), Objects.Num() );
}

void CScene::Exit()
{
	OnExit();
	ObjectDrawPass.Reset();
	DestroyAllObjects();
	Subsystems.Deinitialize();
	SceneManager = nullptr;
}

void CScene::TickScene( float32 DeltaTime )
{
	ElapsedTime += DeltaTime;

	// 記録中なら、シーン名を ID にしておく（以降の計測区間の Owner になる）
	ProfilerOwnerId = NProfiler::GRecorder ? NProfiler::GRecorder->InternString( *GetName() ) : 0u;
	PROFILE_SCOPE_LAZY( SceneScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "TickScene" ) );

	{
		PROFILE_SCOPE_LAZY( PreScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "Subsystems.PreUpdate" ) );
		Subsystems.Tick( DeltaTime, ETickGroup::PreUpdate );
	}
	{
		PROFILE_SCOPE_LAZY( OnTickScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "OnTick" ) );
		if ( const FLiveGameClass* Live = CLiveGameClassSubsystem::Find( *this ) )
		{
			Live->Tick( *this, DeltaTime );
		}
		else
		{
			OnTick( DeltaTime );
		}
	}

	// このフレーム中に生成されたものは次のフレームから Tick する（システムも同じ範囲を対象にする）
	const uint64 TickCutoffId = NextObjectId - 1;
	IJobSystem* Jobs = GetAppSubsystem<IJobSystem>();
	{
		PROFILE_SCOPE_LAZY( SystemsScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "Systems.PreUpdate" ) );
		Systems.Run( NEcs::EPhase::PreUpdate, DeltaTime, TickCutoffId, EcsWorld, TransformWorld, Jobs );
	}

	{
		PROFILE_SCOPE_LAZY( ObjectsScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "Objects.Tick" ) );

		const int32 NumToTick = Objects.Num();
		for ( int32 i = 0; i < NumToTick; ++i )
		{
			// Tick 中の SpawnObject で配列が再確保されても大丈夫なよう、毎回インデックスで取り出す
			CGameObject* Object = Objects[i].Get();
			if ( Object->IsAlive() )
			{
				Object->TickObject( DeltaTime );
			}
		}
	}

	{
		PROFILE_SCOPE_LAZY( SystemsScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "Systems.PostUpdate" ) );
		Systems.Run( NEcs::EPhase::PostUpdate, DeltaTime, TickCutoffId, EcsWorld, TransformWorld, Jobs );
	}

	{
		PROFILE_SCOPE_LAZY( PostScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "Subsystems.PostUpdate" ) );
		Subsystems.Tick( DeltaTime, ETickGroup::PostUpdate );
	}

	{
		PROFILE_SCOPE_LAZY( CleanupScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "RemoveDestroyedObjects" ) );
		RemoveDestroyedObjects();
	}
}

void CScene::DrawScene()
{
	DrawObjectsAndScene( nullptr, true, true );
}

void CScene::SetObjectDrawPass( FObjectDrawPass Pass )
{
	GAME_THREAD_ONLY();
	ObjectDrawPass = Pass ? MakeShared<CSceneObjectDrawPass>( MoveTemp( Pass ) ) : nullptr;
}

void CScene::SetSceneViewPass( FSceneViewPass Pass )
{
	GAME_THREAD_ONLY();
	ObjectDrawPass = Pass ? MakeShared<CSceneObjectDrawPass>( MoveTemp( Pass ) ) : nullptr;
}

void CScene::SetModelSceneView( TCallable<FCamera()> GetCamera, FColor32 Background, TOptional<ESceneRenderPath> OverridePath, ModelSceneForwardOpaquePass ForwardOpaque, TCallable<TArrayView<const FModelSceneSurfaceDraw>()> GetSurfaces, TCallable<TArrayView<const FModelSceneMaterialBinding>()> GetMaterialBindings, ModelSceneGraphSetup SetupGraph, bool bDepthPrepass )
{
	if ( !GetCamera )
	{
		SetObjectDrawPass( {} );
		return;
	}
	const auto View = MakeShared<CModelSceneView>(); // 登録中のビューが描画先と取り込み結果を保持する。
	SetSceneViewPass( [this, View, Camera = MoveTemp( GetCamera ), Background, OverridePath, ForwardOpaque = MoveTemp( ForwardOpaque ), Surfaces = MoveTemp( GetSurfaces ), MaterialBindings = MoveTemp( GetMaterialBindings ), Graph = MoveTemp( SetupGraph ), bDepthPrepass, LastError = FString()]( TArrayView<const FDrawSpan> Spans, FDrawContext& Output, FSceneViewContext* ViewContext ) mutable
	{
		// モデルがないときは描画先を準備せず、シーン共通の処理だけを通す。
		if ( Spans.IsEmpty() )
		{
			return false;
		}
		const CGameInstance* Game = GetGameInstance(); // このシーンを所有するゲームの設定を読む。
		TOptional<ESceneRenderPath> Path = OverridePath; // ビューの指定を優先する。
		if ( !Path.IsSet() && Game )
		{
			Path = Game->GetSceneRenderPath();
		}
		if ( !Path.IsSet() )
		{
			return false;
		}

		FString Error; // 元の描画へ戻る理由。
		const TArrayView<const FModelSceneSurfaceDraw> SurfaceDraws = Surfaces ? Surfaces() : TArrayView<const FModelSceneSurfaceDraw>(); // このフレームに記録する特殊材質を借りる。
		const auto Bindings = MaterialBindings ? MaterialBindings() : TArrayView<const FModelSceneMaterialBinding>(); // モデルの選択材質を置き換える指定を借りる。
		if ( !View->Record( Spans, Output, Path.GetValue(), Camera(), Background, Error, nullptr, ForwardOpaque, SurfaceDraws, Bindings, Graph, bDepthPrepass, ViewContext ) )
		{
			if ( Error != LastError )
			{
				LOG( LogScene, Warning, "Model view in '%s' could not record '%s': %s. Replaying the original draw commands.", *GetName(), NSceneRenderPath::GetName( Path.GetValue() ), *Error );
			}
			LastError = MoveTemp( Error );
			return false;
		}
		LastError.Reset();
		return true;
	} );
}

void CScene::AddSceneDraw( const char* Name, const TCallable<void( FDrawContext& )>& Function )
{
	if ( Name == nullptr || !Function )
	{
		return;
	}
	for ( FSceneDrawEntry& Entry : SceneDraws )
	{
		if ( Entry.Name == Name )
		{
			Entry.Function = Function;
			return;
		}
	}
	FSceneDrawEntry Entry;
	Entry.Name = Name;
	Entry.Function = Function;
	SceneDraws.Add( MoveTemp( Entry ) );
}

bool CScene::RemoveSceneDraw( const char* Name )
{
	for ( int32 i = 0; i < SceneDraws.Num(); ++i )
	{
		if ( Name != nullptr && SceneDraws[i].Name == Name )
		{
			SceneDraws.RemoveAt( i );
			return true;
		}
	}
	return false;
}

void CScene::RedrawForCapture( const TCallable<bool( const CGameObject& )>* Filter )
{
	DrawObjectsAndScene( Filter, Filter == nullptr, false );
}

void CScene::DrawObjectsAndScene( const TCallable<bool( const CGameObject& )>* Filter, bool bDrawSceneOverlay, bool bUseObjectDrawPass )
{
	// Tick されていないシーン（スタックの下にあるもの）も Draw されるので、ここでも ID を更新する
	ProfilerOwnerId = NProfiler::GRecorder ? NProfiler::GRecorder->InternString( *GetName() ) : 0u;
	PROFILE_SCOPE_LAZY( SceneScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "DrawScene" ) );

	if ( bDrawOrderDirty )
	{
		PROFILE_SCOPE_LAZY( SortScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "RebuildDrawList" ) );
		RebuildDrawList();
	}

	// 描画の前に、古くなったワールド値を、ジョブシステムで一斉に計算しておく（呼ばなくても、読む側が最新を計算するので結果は同じ）
	{
		PROFILE_SCOPE_LAZY( TransformScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "Transforms.Update" ) );
		TransformWorld.Update( GetAppSubsystem<IJobSystem>() );
	}

	// 描画システムがあれば、全オブジェクト分の描画を先に（並列に）記録しておく。実行は、下のループで、描画順に 1 つずつ
	IDrawExecutor* Executor = GetDrawExecutor();
	const bool bRunDrawSystems = Executor != nullptr && Systems.HasDrawSystems();
	if ( bRunDrawSystems )
	{
		PROFILE_SCOPE_LAZY( RecordScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "Systems.Draw" ) );
		Systems.Run( NEcs::EPhase::Draw, 0.0f, ~0ull, EcsWorld, TransformWorld, GetAppSubsystem<IJobSystem>() );
	}

	const auto DrawObjects = [&]( IDrawExecutor* ObjectExecutor, FDrawBuffer& Commands ) // 通常表示・ユーザーのパス・撮影とも、一つの順序で各オブジェクトを呼ぶ。
	{
		PROFILE_SCOPE_LAZY( ObjectsScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "Objects.Draw" ) );
		for ( int32 i = 0; i < DrawList.Num(); ++i )
		{
			CGameObject* Object = DrawList[i];
			if ( !Object->IsAlive() || !Object->IsVisible() || ( Filter != nullptr && !( *Filter )( *Object ) ) )
			{
				continue;
			}

			// オブジェクトごとに一つの独立した範囲を作る。何も記録しなかったオブジェクトは実行先を呼ばない。
			Commands.Clear();
			Commands.bShareShaderMeshes = true; // 実行先と追加パスには GetCommands で不変形状の所有も渡す。
			FDrawContext CommandList( Commands );
			Object->DrawObject( CommandList );
			if ( ObjectExecutor != nullptr && CommandList.GetNumWords() > 0 )
			{
				ObjectExecutor->Execute( CommandList.GetCommands() );
			}

			// そのオブジェクトの描画システムの出力は、Draw の直後に流す
			if ( bRunDrawSystems )
			{
				Systems.ReplayDraw( Object->GetEntitySlot(), *ObjectExecutor );
			}
		}
	};
	const auto ActivePass = bUseObjectDrawPass && Executor && ObjectDrawPass && !ObjectDrawPass->IsRecording() ? ObjectDrawPass : nullptr; // 途中で登録を変更しても今回の方式を保持する。
	const auto RenderWorld = [&]()
	{
		if ( ActivePass )
		{
			ActivePass->Run( *Executor, DrawObjects );
		}
		else
		{
			DrawObjects( Executor, ObjectCommandList );
		}
	};

	// 通常のシーン描画だけを拡張する。撮影のために再描画するときは画面用の処理を重ねない。
	auto* Passes = bUseObjectDrawPass && Executor && IsInGameThread() ? GetAppSubsystem<CRenderPassSubsystem>() : nullptr; // シーンをまたいで共有する登録先。
	if ( Passes && Passes->HasBindings() )
	{
		const auto* Platform = GetAppSubsystem<IPlatform>(); // フレームごとに現在の画面寸法を渡す。
		const FSceneRenderInputs Inputs{ this, Platform ? Platform->GetScreenWidth() : 0, Platform ? Platform->GetScreenHeight() : 0 }; // モデルがないシーンでも有効。
		FString Reason; // 失敗した拡張だけを破棄し、オーバーレイは通常どおり描く。
		bool bSuccess = true; // 主ビューを提供する場合だけ、途中の段階を同じグラフへ追加する。
		if ( ActivePass && ActivePass->HasSceneView() )
		{
			bSuccess = CSceneRenderer::RenderSceneWithView( Inputs, *Executor, *Passes, [&]( FSceneViewContext& View )
			{
				// PreRender 内で登録が変わる場合も、実際に使う段階だけを有効にする。
				if ( Passes->HasViewBindings() )
				{
					ActivePass->Run( *Executor, DrawObjects, &View, &Reason );
				}
				else
				{
					RenderWorld();
				}
			}, &Reason );
		}
		else
		{
			bSuccess = CSceneRenderer::RenderScene( Inputs, *Executor, *Passes, RenderWorld, &Reason );
		}
		if ( !bSuccess )
		{
			LOG( LogScene, Warning, "Scene pass in '%s' failed: %s", *GetName(), *Reason );
		}
	}
	else
	{
		RenderWorld();
	}

	if ( bDrawSceneOverlay )
	{
		// シーン全体の描画（デバッグ表示など）。オブジェクトと同じ流れで、コマンドリストを空にして記録させ、実行する
		if ( Executor != nullptr && SceneDraws.Num() > 0 )
		{
			PROFILE_SCOPE_LAZY( SceneDrawScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "SceneDraws" ) );
			for ( int32 i = 0; i < SceneDraws.Num(); ++i )
			{
				ObjectCommandList.Clear();
				FDrawContext CommandList( ObjectCommandList );
				SceneDraws[i].Function( CommandList );
				if ( CommandList.GetNumWords() > 0 )
				{
					Executor->Execute( CommandList.GetCommands() );
				}
			}
		}

		PROFILE_SCOPE_LAZY( OnDrawScope, FProfileScope( NProfileCategory::Scene, ProfilerOwnerId, "OnDraw" ) );
		if ( const FLiveGameClass* Live = CLiveGameClassSubsystem::Find( *this ) )
		{
			Live->DrawScene( *this );
		}
		else
		{
			OnDraw();
		}
	}
}

#pragma endregion

#pragma region VirtualDefaults

// 仮想関数は vtable 経由で呼ばれインライン展開できないので、ヘッダーではなくここで定義する

void CScene::OnEnter()
{
}

void CScene::OnExit()
{
}

void CScene::OnPause()
{
}

void CScene::OnResume()
{
}

void CScene::OnTick( float32 DeltaTime )
{
}

void CScene::OnDraw()
{
}

#pragma endregion
