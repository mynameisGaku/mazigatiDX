
#include "Library/Core/Types/Numeric.h"
#include "Library/Core/Interfaces/Render/IDrawExecutor.h"
#include "Library/Framework/Animation/ModelAnimator.h"
#include "Library/Framework/Asset/Asset.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Model/StaticModelSurface.h"
#include "Library/Framework/Audio/AudioComponents.h"
#include "Library/Framework/Audio/AudioTypes.h"
#include "Library/Framework/Effect/EffectComponent.h"
#include "Library/Framework/Render/Camera/Billboard.h"
#include "Library/Framework/World/Runtime/WorldModelMaterialEffect.h"
#include "Library/Framework/World/Runtime/WorldRender.h"
#include "Library/Framework/World/Runtime/WorldSpawner.h"

//=============================================================================
// Framework が持つ部品の設置（Model / Billboard / Mesh / Sound / Effect）
//   物理（Collider）は、Framework が Physics を知らないように、Physics 側が登録する（NPhysicsWorld::RegisterSpawners）。
//=============================================================================
namespace
{
	void SpawnModel( FWorldSpawnContext& Context )
	{
		if ( !Context.Definition.Model.IsSet() )
		{
			return;
		}
		const FWorldModel& Spec = Context.Definition.Model.GetValue();
		if ( Context.Assets == nullptr )
		{
			Context.Warn( "the model '" + Spec.Path + "' was not placed: the asset manager is not running" );
			return;
		}
		if ( Spec.Path.IsEmpty() )
		{
			Context.Warn( "the model has no file" );
			return;
		}
		const TSharedPtr<CModel> Model = Context.Assets->LoadModel( Spec.Path );
		if ( !Model.IsValid() )
		{
			Context.Warn( "the model '" + Spec.Path + "' could not be loaded" );
			return;
		}

		// アニメーション集があれば、その設定（クリップ・補正）を使う。無い、または読めなければ、モデルに入っているアニメーションをそのまま
		FModelAnimator Animator;
		if ( !Spec.Animations.IsEmpty() )
		{
			if ( const TSharedPtr<CModelAnimationAsset> Set = Context.Assets->LoadModelAnimations( Spec.Animations ); Set.IsValid() )
			{
				Animator = Set->CreateAnimatorFor( Model );
			}
			else
			{
				Context.Warn( "the animation set '" + Spec.Animations + "' could not be loaded; the model's own animations are used" );
			}
		}
		if ( !Animator.Instance.IsValid() )
		{
			Animator = FModelAnimator( Model->CreateInstance() );
			Animator.AddClipsFrom( Model );
		}
		if ( !Animator.Instance.IsValid() )
		{
			Context.Warn( "the model '" + Spec.Path + "' cannot be shown (it has no mesh?)" );
			return;
		}

		Animator.Speed = Spec.Speed;
		if ( !Spec.Clip.IsEmpty() && !Animator.Play( Spec.Clip, 0.0f ) )
		{
			Context.Warn( "the model has no clip named '" + Spec.Clip + "'" );
		}
		// 有効なモデル材質効果だけを設置時に準備し、失敗時はAnimatorの既定描画へ戻す。
		if ( Spec.MaterialEffect.IsSet() )
		{
			// 保存された任意設定を参照し、無効中は従来のnative描画を保つ。
			const FWorldModelMaterialEffect& Binding = Spec.MaterialEffect.GetValue();
			if ( Binding.Effect.Material.bEnabled )
			{
				// 対応する実行先を一度だけ取得する借用ポインター。
				IDrawExecutor* Executor = Context.Scene.GetDrawExecutor();
				if ( !Binding.IsValidSettings() )
				{
					Context.Warn( FString::Printf( "モデル材質効果の材質%dの設定が不正なため、通常描画を使います", Binding.MaterialIndex ) );
				}
				else if ( Executor == nullptr )
				{
					Context.Warn( FString::Printf( "モデル材質効果の材質%dを使う描画先がないため、通常描画を使います", Binding.MaterialIndex ) );
				}
				else if ( !NAssetService::IsMainThread() )
				{
					Context.Warn( FString::Printf( "モデル材質効果の材質%dの準備はメインスレッドで行う必要があるため、通常描画を使います", Binding.MaterialIndex ) );
				}
				else if ( !Executor->SupportsModelMaterialEffects() )
				{
					Context.Warn( FString::Printf( "描画先がモデル材質効果の材質%dに対応していないため、通常描画を使います", Binding.MaterialIndex ) );
				}
				else if ( !Model->IsReady() )
				{
					Context.Warn( FString::Printf( "モデル材質効果の材質%dはモデルの読み込み完了前のため、通常描画を使います", Binding.MaterialIndex ) );
				}
				else if ( Animator.Instance->GetNumAttached() > 0 )
				{
					Context.Warn( FString::Printf( "モデル材質効果の材質%dはアニメーションが結び付いたモデルに準備できないため、通常描画を使います", Binding.MaterialIndex ) );
				}
				else if ( !Animator.PrepareMaterialEffect( Binding.MaterialIndex, Binding.Effect, [Assets = Context.Assets]( const FString& Path ) { return Assets->LoadTexture( Path ); }, *Executor, Binding.bTwoSided ) )
				{
					Context.Warn( FString::Printf( "モデル材質効果の材質%dは面情報または効果画像を準備できないため、通常描画を使います", Binding.MaterialIndex ) );
				}
			}
		}
		if ( !Spec.MaterialAssets.IsEmpty() && !NWorld::PrepareStaticModelMaterials( Animator, Spec, Model->CreateStaticSurfaceSnapshot() ) )
		{
			Context.Warn( "モデルの表面材質を準備できないため、元の材質で描画します" );
		}
		Context.Object.AddData( Animator );
	}

	void SpawnBillboard( FWorldSpawnContext& Context )
	{
		if ( !Context.Definition.Billboard.IsSet() )
		{
			return;
		}
		const FWorldBillboard& Spec = Context.Definition.Billboard.GetValue();
		if ( Context.Assets == nullptr )
		{
			Context.Warn( "the billboard '" + Spec.Texture + "' was not placed: the asset manager is not running" );
			return;
		}
		const TSharedPtr<CTexture> Texture = Spec.Texture.IsEmpty() ? TSharedPtr<CTexture>() : Context.Assets->LoadTexture( Spec.Texture );
		if ( !Texture.IsValid() )
		{
			Context.Warn( "the billboard's image '" + Spec.Texture + "' could not be loaded" );
			return;
		}

		bool bRectApplied = true;
		const FBillboard Board = NWorld::MakeBillboard( Spec, Texture, &bRectApplied );
		if ( !bRectApplied )
		{
			Context.Warn( "the billboard's rectangle could not be used (the image size is not known yet, or the rectangle is empty)" );
		}
		Context.Object.AddData( Board );
	}

	void SpawnMesh( FWorldSpawnContext& Context )
	{
		if ( !Context.Definition.Mesh.IsSet() )
		{
			return;
		}
		const FEditMesh& Mesh = Context.Definition.Mesh.GetValue();
		if ( Mesh.GetNumTriangles() == 0 )
		{
			Context.Warn( "the mesh has no usable faces and was not placed" );
			return;
		}
		const FMeshRenderer Renderer = NWorld::MakeMeshRenderer( Mesh, [&Context]( const FString& Path )
		{
			const TSharedPtr<CTexture> Texture = Context.Assets != nullptr ? Context.Assets->LoadTexture( Path ) : TSharedPtr<CTexture>();
			if ( !Texture.IsValid() )
			{
				Context.Warn( "the mesh material's image '" + Path + "' could not be loaded (the material is drawn with its colour only)" );
			}
			return Texture;
		} );
		if ( !Renderer.IsValid() )
		{
			Context.Warn( "the mesh could not be made (the asset manager is not running, or the mesh is too big)" );
			return;
		}
		if ( Renderer.HasEffectPreparationFailures() )
		{
			Context.Warn( "有効な材質効果の画像または描画用データを準備できず、該当slotは非表示になります" );
		}
		Context.Object.AddData( Renderer );
	}

	void SpawnSound( FWorldSpawnContext& Context )
	{
		if ( !Context.Definition.Sound.IsSet() )
		{
			return;
		}
		const FWorldSound& Spec = Context.Definition.Sound.GetValue();
		if ( Context.Assets == nullptr )
		{
			Context.Warn( "the sound '" + Spec.Path + "' was not placed: the asset manager is not running" );
			return;
		}
		const TSharedPtr<CSound> Sound = Spec.Path.IsEmpty() ? TSharedPtr<CSound>() : Context.Assets->LoadSound( Spec.Path );
		if ( !Sound.IsValid() )
		{
			Context.Warn( "the sound '" + Spec.Path + "' could not be loaded" );
			return;
		}

		CAudioSourceComponent* Source = Context.Object.AddComponent<CAudioSourceComponent>( Sound );
		EAudioBus Bus = EAudioBus::Ambient;
		if ( !TryParse( Spec.Bus, Bus ) )
		{
			Context.Warn( "the sound's bus '" + Spec.Bus + "' is unknown; Ambient is used" );
		}
		Source->SetBus( Bus );
		Source->SetVolume( Spec.Volume );
		Source->SetPitch( Spec.Pitch );
		Source->SetLoop( Spec.bLoop );
		Source->SetRange( Spec.MinDistance, Spec.MaxDistance );
		Source->SetAutoPlay( Spec.bAutoPlay );
	}

	void SpawnEffect( FWorldSpawnContext& Context )
	{
		if ( !Context.Definition.Effect.IsSet() )
		{
			return;
		}
		const FWorldEffect& Spec = Context.Definition.Effect.GetValue();
		if ( Context.Assets == nullptr )
		{
			Context.Warn( "the effect '" + Spec.Path + "' was not placed: the asset manager is not running" );
			return;
		}
		if ( Spec.Path.IsEmpty() )
		{
			Context.Warn( "the effect has no file" );
			return;
		}
		// 読み込めるかは、始めるとき（Play）に分かる。ここでは、扱えるバックエンドがあるかだけを見る
		if ( FEffectBackendRegistry::Global().Find( Spec.Path ) == nullptr )
		{
			Context.Warn( "the effect '" + Spec.Path + "' was not placed: no effect backend handles this kind of file" );
			return;
		}

		CEffectComponent* Effect = Context.Object.AddComponent<CEffectComponent>( Spec.Path );
		FEffectPlayParams Params;
		Params.Scale = Spec.Scale;
		Params.Speed = Spec.Speed;
		Params.Seed = static_cast<uint32>( NMath::Max( Spec.Seed, 0 ) );
		Params.Loop = Spec.Loop;
		Effect->SetParams( Params );
		Effect->SetAutoPlay( Spec.bAutoPlay );
	}
}

bool NWorld::PrepareStaticModelMaterials( FModelAnimator& Animator, const FWorldModel& Model, const TSharedPtr<const FStaticModelSurface>& Surface )
{
	Animator.SurfaceRenderer.Reset();
	Animator.SurfaceSource.Reset();
	if ( !Surface || !Animator.Instance || Surface->GetSource() != Animator.Instance->GetSource() || Animator.Instance->GetNumAttached() > 0 || !Model.Clip.IsEmpty() || Model.bInvalidMaterialAssets || Model.MaterialAssets.IsEmpty() || ( Model.MaterialEffect && Model.MaterialEffect->Effect.Material.bEnabled ) )
	{
		return false;
	}
	const auto& Data = Surface->GetData(); // 描画範囲と元の材質番号を同じ時点のスナップショットから取得する。
	auto Renderer = MakeShared<FMeshRenderer>(); // 全範囲を用意できるまで個体へ登録しない。
	Renderer->Buffer = CMeshBuffer::Create( Data.Vertices, Data.Indices );
	if ( !Renderer->Buffer )
	{
		return false;
	}
	int32 NextIndex = 0; // 頂点番号の列を、飛びや重なりなく元の順序で消費する。
	bool bApplied = false; // すべてが未指定なら元モデルの描画を保つ。
	for ( const auto& Section : Data.Sections )
	{
		if ( Section.FirstIndex != NextIndex || Section.NumIndices < 3 || Section.NumIndices % 3 != 0 || Section.NumIndices > Data.Indices.Num() - NextIndex || !Data.Materials.IsValidIndex( Section.MaterialIndex ) )
		{
			return false;
		}
		const auto& Original = Data.Materials[Section.MaterialIndex]; // 未指定の範囲には元の拡散画像と両面指定を残す。
		FMeshDrawBatch Batch; // 材質が複数範囲に分かれる場合も、面の順序を変えない。
		Batch.StartIndex = NextIndex;
		Batch.NumIndices = Section.NumIndices;
		Batch.BorrowedTexture = Original.BorrowedDiffuseTexture;
		Batch.bTwoSided = Original.bDoubleSided;
		// 元のモデル描画は拡散画像があるか、範囲の頂点色が透けるときにアルファ合成を行う。
		Batch.bModelAlpha = Batch.BorrowedTexture >= 0 || Original.bTranslucent;
		for ( int32 Offset = 0; Offset < Section.NumIndices && !Batch.bModelAlpha; ++Offset )
		{
			const uint32 Index = Data.Indices[NextIndex + Offset]; // バッファ作成時に全添字を検証済み。
			Batch.bModelAlpha = Data.Vertices[static_cast<int32>( Index )].Color[3] < 255;
		}
		if ( Model.MaterialAssets.IsValidIndex( Section.MaterialIndex ) && !Model.MaterialAssets[Section.MaterialIndex].IsEmpty() )
		{
			const FString& Path = Model.MaterialAssets[Section.MaterialIndex]; // 同じ番号の全範囲で同じ材質を使う。
			if ( !IsValidMaterialAssetPath( Path ) )
			{
				return false;
			}
			const TArrayView<const uint32> Indices( Data.Indices.GetData() + NextIndex, Section.NumIndices ); // 今回置き換える範囲だけを渡す。
			Batch.Surface = MakeMeshSurface( Data.Vertices, Indices, Path );
			if ( !Batch.Surface )
			{
				return false;
			}
			bApplied = true;
		}
		Renderer->Batches.Add( MoveTemp( Batch ) );
		NextIndex += Section.NumIndices;
	}
	if ( !bApplied || NextIndex != Data.Indices.Num() )
	{
		return false;
	}
	Animator.SurfaceSource = Surface->GetSource();
	Animator.SurfaceRenderer = MoveTemp( Renderer );
	return true;
}

void NWorld::RegisterBuiltinSpawners( FWorldSpawnerRegistry& Registry )
{
	Registry.Add( "Model", SpawnModel );
	Registry.Add( "Billboard", SpawnBillboard );
	Registry.Add( "Mesh", SpawnMesh );
	Registry.Add( "Sound", SpawnSound );
	Registry.Add( "Effect", SpawnEffect );
}
