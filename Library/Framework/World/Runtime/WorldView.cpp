// SPDX-License-Identifier: MIT
#include "WorldView.h"
#include "WorldCapture.h"
#include "WorldPostProcess.h"

#include "Library/Core/Interfaces/Platform/IPlatform.h"
#include "Library/Framework/Render/Mesh/MeshSurfacePass.h"
#include "Library/Framework/Render/Scene/SurfaceSceneCapture.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/Animation/ModelAnimator.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Component/TransformComponent.h"
#include "Library/Framework/Effect/EffectComponent.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Material/Material.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Draw/DrawScopes.h"
#include "Library/Framework/Scene/Scene.h"
#include "Library/Framework/World/Runtime/WorldPlaySubsystem.h"
#include "Library/Framework/World/Runtime/WorldRender.h"
#include "Library/Framework/World/Runtime/WorldSpawner.h"

namespace
{
	// 標準の自動描画だけを引き取る。更新は引き続きシーンの既存システムが担当する。
	template<typename T>
	class TWorldDrawGroup
	{
	public:
		// 個別の描画を指定した部品と、配置されていない部品はそのままにする。
		void Collect( const TSharedPtr<CGameObject>& Object )
		{
			if ( T* Part = Object->GetData<T>(); Part && Part->bAutoDraw )
			{
				Objects.Add( Object );
				Part->bAutoDraw = false;
			}
		}

		// 候補がなければ並べ替え用の命令を省略できる。
		bool IsEmpty() const { return Objects.IsEmpty(); }

		// 破棄、非表示、部品の取り外しを反映する。再配置され得る部品のアドレスは記録しない。
		template<typename TRecord>
		void Record( TRecord&& DrawPart ) const
		{
			for ( const TWeakPtr<CGameObject>& Weak : Objects )
			{
				const auto Object = Weak.Pin(); // 描画中だけ所有する。
				if ( !Object || !Object->IsAlive() || !Object->IsVisible() )
				{
					continue;
				}
				const T* Part = Object->GetData<T>(); // 自動描画に戻った部品を二重に描かない。
				const auto* Transform = Object->GetComponent<CTransformComponent>(); // 親と物理の更新後の位置。
				if ( Part && !Part->bAutoDraw && Transform )
				{
					DrawPart( *Part, *Transform );
				}
			}
		}

		// 表示を作り直す前に、まだ生きている配置物の描画を元の担当へ戻す。
		void Release()
		{
			for ( const TWeakPtr<CGameObject>& Weak : Objects )
			{
				if ( const auto Object = Weak.Pin(); Object && Object->IsAlive() )
				{
					if ( T* Part = Object->GetData<T>() )
					{
						Part->bAutoDraw = true;
					}
				}
			}
			Objects.Reset();
		}

	private:
		TArray<TWeakPtr<CGameObject>> Objects; // ワールドを消した後に配置物を残さない。
	};

	// ゲーム側の表示や操作案内を重ねる前に、配置物を同じ奥行きと光で描く。
	class CWorldView final : public CGameObject
	{
	public:
		// 既存の表示を更新する場合も、画面とシーンにつき一つの描画先だけを使う。
		void Configure( const FCamera& InCamera, const FWorldEnvironment& InEnvironment )
		{
			ReleaseObjects();
			bNeedsSurfaceInput = false;
			Camera = InCamera;
			PlayerCamera.Reset();
			PostProcess.Reset();
			Environment = InEnvironment;
			bTargetChecked = false;
			for ( const auto& Object : GetScene()->GetObjects() )
			{
				if ( !Object->IsAlive() || !Object->HasData<FWorldObjectRef>() )
				{
					continue;
				}
				Meshes.Collect( Object );
				Models.Collect( Object );
				Boards.Collect( Object );
				// 生成済みの配置から一度だけ調べる。通常のワールドは画面に直接描ける。
				if ( const auto* Mesh = Object->GetData<FMeshRenderer>(); Mesh && CMeshSurfacePass::NeedsSceneInput( *Mesh ) )
				{
					bNeedsSurfaceInput = true;
				}
				if ( const auto* Model = Object->GetData<FModelAnimator>(); Model && Model->SurfaceRenderer && CMeshSurfacePass::NeedsSceneInput( *Model->SurfaceRenderer ) )
				{
					bNeedsSurfaceInput = true;
				}
				if ( Object->GetComponent<CEffectComponent>() )
				{
					// 自動再生が最初の更新で始まる前に、粒子の描画先だけを決める。
					Object->GetOrAddData<FEffectPlayer>();
				}
				Effects.Collect( Object );
			}
		}

		// 太陽や天空光の設定を保持し、現在の視点に届く画面効果だけを合成する。
		FWorldEnvironment GetViewEnvironment( bool bIncludeObserver, FCamera& OutCamera, uint32* OutViewId = nullptr ) const
		{
			const FWorldCamera* Active = nullptr; // 自由視点と代わりの視点には、配置カメラの効果を重ねない。
			OutCamera = GetViewCamera( bIncludeObserver, &Active, OutViewId );
			FWorldEnvironment Result = PostProcess.Resolve( Environment, OutCamera.Position ); // 先に位置に応じた領域を合成する。
			if ( Active )
			{
				NWorld::BlendCameraPostProcess( Result, Active->PostProcess );
			}
			return Result;
		}

		// 起動時とワールドを置き直したときに追跡する領域を決める。
		void FollowPostProcess( const FWorldInstance& World, const FWorldDefinition& Definition )
		{
			PostProcess.Bind( World, Definition );
		}

		// 置かなかった親の子や、無効なカメラを飛ばし、最初に使えるカメラ一つだけを弱い参照で追う。
		void FollowPlayerCamera( const FWorldInstance& World, const FWorldDefinition& Definition )
		{
			for ( const FWorldObject& Object : Definition.Objects )
			{
				if ( !Object.bEnabled || !Object.Camera.IsSet() || !Object.Camera->bAutoActivate )
				{
					continue;
				}
				const auto Placed = World.FindById( Object.Id ); // 無効な親を持つ子は配置されない。
				const auto* Transform = Placed ? Placed->GetComponent<CTransformComponent>() : nullptr; // 親も含めた初期姿勢。
				if ( Transform && Object.Camera->MakeCamera( Transform->GetWorldTransform() ).IsValid() )
				{
					PlayerCamera = Placed;
					PlayerViewId = static_cast<uint32>( Object.Id );
					Lens = Object.Camera.GetValue();
					return;
				}
			}
		}

		// ゲームのカメラは上書きせず、自由カメラを操作中の表示にだけ別の視点を選ぶ。
		FCamera GetViewCamera( bool bIncludeObserver, const FWorldCamera** OutLens = nullptr, uint32* OutViewId = nullptr ) const
		{
			if ( OutViewId )
			{
				*OutViewId = 0; // 代わりの開始視点。
			}
			if ( OutLens )
			{
				*OutLens = nullptr;
			}
			if ( bIncludeObserver )
			{
				const auto* Instance = GetScene()->GetGameInstance(); // ワールドを実行しているゲーム。
				const auto* Play = Instance ? Instance->GetSubsystem<CWorldPlaySubsystem>() : nullptr; // 通常起動では存在しない。
				if ( Play && Play->IsObserver() )
				{
					if ( OutViewId )
					{
						*OutViewId = static_cast<uint32>( INDEX_NONE ); // F8 の自由視点は配置カメラと履歴を共有しない。
					}
					return Play->GetObserverCamera();
				}
			}
			if ( const auto Placed = PlayerCamera.Pin(); Placed && Placed->IsAlive() )
			{
				if ( const auto* Transform = Placed->GetComponent<CTransformComponent>() )
				{
					const FCamera Current = Lens.MakeCamera( Transform->GetWorldTransform() ); // 移動や親の回転が済んだ姿勢で映す。
					if ( Current.IsValid() )
					{
						if ( OutLens )
						{
							*OutLens = &Lens;
						}
						if ( OutViewId )
						{
							*OutViewId = PlayerViewId;
						}
						return Current;
					}
				}
			}
			return Camera;
		}

		// 空、形状、粒子、色補正の順に記録する。中間画像を使えない場合は直接描く。
		void Draw( FDrawContext& Draw ) override
		{
			FCamera ViewCamera; // 空と物体に同じ向きと投影を使う。
			uint32 ViewId = 0; // 描画先が同じでも視点ごとに明るさを追う。
			const FWorldEnvironment Post = GetViewEnvironment( true, ViewCamera, &ViewId ); // 実際に表示する視点とその効果を一緒に選ぶ。
			const bool bNeedsTarget = bNeedsSurfaceInput || Post.bOverrideExposure || Post.Exposure.IsAutomatic() || Post.bOverrideBloom || NWorld::HasPostProcess( Post ); // 無効なら画面へ直接描く。
			PrepareTarget( bNeedsTarget ); // 一時停止中の画面サイズ変更も描画前に反映する。
			const bool bOffscreen = bNeedsTarget && Target && NWorld::PushViewTarget( Draw, Target, Post, ViewId ); // 色補正の前に全体を合成する。
			if ( bOffscreen )
			{
				Draw.Clear( FColor32::Black );
			}
			Draw.ClearDepth();
			Draw.Depth( FDepthState::Disabled() );
			NWorld::DrawSky( Draw, Environment, Width, Height, ViewCamera );
			RecordObjects( Draw, ViewCamera, bOffscreen ? Target.Get() : nullptr );
			if ( bOffscreen )
			{
				Draw.PopTarget();
				Draw.Depth( FDepthState::Disabled() );
				Draw.Blend( EDrawBlend::Opaque );
				Draw.Tint( FColor32::White );
				if ( !NWorld::DrawWorldPostProcess( Draw, Post, Target, PostMaterial, Width, Height ) )
				{
					Draw.Image( 0.0f, 0.0f, Target );
				}
			}
		}

		// 表示だけが破棄された場合も、残る配置物を描画できる状態に戻す。
		void OnDestroy() override
		{
			ReleaseObjects();
		}

	private:
		// カメラを共有し、光を受ける形状の手前にある粒子だけを重ねる。
		void RecordObjects( FDrawContext& Draw, const FCamera& ViewCamera, const CRenderTarget* Owner )
		{
			FCameraScope View( Draw, ViewCamera ); // カメラはこの表示の中でだけ使う。
			if ( !View.IsPushed() )
			{
				return;
			}
			Draw.Depth( FDepthState::Normal() );
			Draw.DefaultLight( false );
			Draw.UseLighting( true );
			{
				FLightScope Sun( Draw, NWorld::MakeSunLight( Environment ) ); // 太陽光。
				FLightScope Sky( Draw, NWorld::MakeSkyLight( Environment ) ); // 空の明るさ。
				const FMaterialSceneState SurfaceScene = NWorld::MakeSurfaceScene( Environment, ViewCamera, Width, Height, static_cast<float32>( GetScene()->GetElapsedTime() ) ); // 物体ごとに照明と投影を計算し直さない。
				CMeshSurfacePass Surfaces( SurfaceScene, Owner, &Capture ); // 全ての配置を同じカメラで並べる。
				const auto RecordGeometry = [&]( CMeshSurfacePass& Pass )
				{
					Meshes.Record( [&]( const FMeshRenderer& Mesh, const CTransformComponent& Transform ) { NWorld::RecordPlacedMesh( Draw, Mesh, Transform.GetWorldTransform(), &Pass ); } );
					Models.Record( [&]( const FModelAnimator& Model, const CTransformComponent& Transform ) { Model.Record( Draw, Transform.GetWorldTransform().ToMatrix(), &Pass ); } );
					Boards.Record( [&]( const FBillboard& Board, const CTransformComponent& Transform ) { Pass.AddBillboard( Board, Transform.GetWorldTransform() ); } );
				};
				RecordGeometry( Surfaces );
				Surfaces.RecordReflections( Draw, [&]( const FCamera& Camera, int32 Size )
				{
					NWorld::DrawSky( Draw, Environment, Size, Size, Camera );
					FCameraScope FaceCamera( Draw, Camera ); // 撮影の終了後にプレイヤーの視点を復元する。
					if ( !FaceCamera.IsPushed() )
					{
						return false;
					}
					Draw.Depth( FDepthState::Normal() );
					const auto Face = NWorld::MakeSurfaceScene( Environment, Camera, Size, Size, SurfaceScene.Time ); // 撮影中の時刻を固定する。
					CMeshSurfacePass Reflected( Face, nullptr, nullptr, true ); // 反射像に別のガラスを描いて再帰するのを防ぐ。
					RecordGeometry( Reflected );
					Reflected.RecordTranslucency( Draw );
					return true;
				} );
				Surfaces.RecordTranslucency( Draw );
			}
			Draw.Depth( FDepthState::ReadOnly() );
			Draw.UseLighting( false );
			Draw.WorldMatrix( FMatrix4x4::Identity );
			Effects.Record( [&]( const FEffectPlayer& Effect, const CTransformComponent& )
			{
				if ( Effect.Playback )
				{
					Effect.Playback->Record( Draw );
				}
			} );
		}

		// 画面効果や背景を読む材質がないときは中間画像への描画を省く。
		void PrepareTarget( bool bNeedsTarget )
		{
			const auto* Platform = GetAppSubsystem<IPlatform>(); // ゲームが実際に描く解像度。
			const int32 NewWidth = Platform ? Platform->GetScreenWidth() : 0; // 描画先の幅。
			const int32 NewHeight = Platform ? Platform->GetScreenHeight() : 0; // 描画先の高さ。
			if ( Width == NewWidth && Height == NewHeight && bTargetChecked )
			{
				return;
			}
			Width = NewWidth;
			Height = NewHeight;
			bTargetChecked = bNeedsTarget;
			if ( !bNeedsTarget )
			{
				// 同じ画面サイズで領域に出入りしたときは作成済みの画像を使い回す。
				if ( Target && ( Target->GetDesc().Width != Width || Target->GetDesc().Height != Height ) )
				{
					Target.Reset();
				}
				return;
			}
			if ( Target && Target->GetDesc().Width == Width && Target->GetDesc().Height == Height )
			{
				return;
			}
			Target.Reset();
			FRenderTargetDesc Desc; // 全配置物とエフェクトで深度を共有する。
			Desc.Width = Width;
			Desc.Height = Height;
			if ( auto* Assets = GetAppSubsystem<CAssetSubsystem>(); Assets && Desc.IsValid() )
			{
				Target = Assets->CreateRenderTarget( FString::Printf( "World/View/%p/%dx%d", static_cast<void*>( this ), Width, Height ), Desc );
			}
		}

		// 更新や個体の所有には手を触れず、描画先だけを戻す。
		void ReleaseObjects()
		{
			Meshes.Release();
			Models.Release();
			Boards.Release();
			Effects.Release();
		}

		CWorldPostProcess PostProcess; // 現在のワールド内の領域。
		FCamera Camera; // 追跡相手がいないときの視点と投影。
		TWeakPtr<CGameObject> PlayerCamera; // カメラの寿命を延ばさず配置物の現在位置を追う。
		uint32 PlayerViewId = 0; // プレイヤーに割り当てたカメラの物体番号。
		FWorldCamera Lens; // 起動時のカメラ設定。位置と向きだけは配置物から毎回読む。
		FWorldEnvironment Environment; // 親ワールドの太陽光と色補正。
		int32 Width = 0; // 画面の横幅。
		int32 Height = 0; // 画面の高さ。
		bool bNeedsSurfaceInput = false; // 水かガラスを含む配置では画面効果がなくても深度を読める描画先を使う。
		CSurfaceSceneCapture Capture; // カメラの変化に合わせて毎回内容だけを更新する。
		bool bTargetChecked = false; // 未対応の描画先に毎フレーム確保を依頼せず、設定や寸法が変わったときに再試行する。
		TSharedPtr<CRenderTarget> Target; // 色補正前の画面。
		TSharedPtr<CMaterial> PostMaterial; // この画面専用の色補正設定。
		TWorldDrawGroup<FMeshRenderer> Meshes; // 編集メッシュ。
		TWorldDrawGroup<FModelAnimator> Models; // アニメーションを含むモデル。
		TWorldDrawGroup<FBillboard> Boards; // 画像を貼った板。
		TWorldDrawGroup<FEffectPlayer> Effects; // 半透明と加算合成の粒子。
	};

	// 設定変更時は同じ表示を使い回し、初回だけ他の物体より手前の描画順に固定する。
	TSharedPtr<CWorldView> FindOrCreateView( CScene& Scene )
	{
		auto View = Scene.FindObject<CWorldView>(); // 既に設定されたワールドの表示。
		if ( !View )
		{
			View = Scene.SpawnObject<CWorldView>();
			View->SetDrawOrder( TNumericLimits<int32>::Min() );
			View->AddData<FWorldCaptureExclusion>();
		}
		return View;
	}
}

void NWorld::AttachView( CScene& Scene, const FCamera& Camera, const FWorldEnvironment& Environment )
{
	GAME_THREAD_ONLY();
	if ( Camera.IsValid() )
	{
		FindOrCreateView( Scene )->Configure( Camera, Environment );
	}
}

void NWorld::AttachPlayView( CScene& Scene, const FWorldInstance& World, const FWorldDefinition& Definition, const FCamera& Fallback )
{
	GAME_THREAD_ONLY();
	if ( Fallback.IsValid() )
	{
		const auto View = FindOrCreateView( Scene ); // 配置物の描画とカメラの追跡を同じ表示に結び付ける。
		View->GetOrAddData<FWorldCaptureExclusion>().PlayDefinition = World.GetDefinition();
		View->Configure( Fallback, Definition.Settings.Environment );
		View->FollowPlayerCamera( World, Definition );
		View->FollowPostProcess( World, Definition );
	}
}

bool NWorld::GetViewEnvironment( CScene& Scene, FWorldEnvironment& Out, bool bIncludeObserver )
{
	GAME_THREAD_ONLY( false );
	const auto View = Scene.FindObject<CWorldView>(); // カメラと同じ表示から現在の画面効果を取得する。
	if ( !View )
	{
		return false;
	}
	FCamera Camera; // 描画時と同じ視点を選ぶ。
	Out = View->GetViewEnvironment( bIncludeObserver, Camera );
	return true;
}

bool NWorld::GetViewCamera( CScene& Scene, FCamera& Out, bool bIncludeObserver )
{
	GAME_THREAD_ONLY( false );
	const auto View = Scene.FindObject<CWorldView>(); // 一度も表示が設定されていなければ視点は無い。
	if ( !View )
	{
		return false;
	}
	Out = View->GetViewCamera( bIncludeObserver );
	return true;
}
