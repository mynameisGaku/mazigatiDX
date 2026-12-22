// SPDX-License-Identifier: NOASSERTION
#include "WorldMeshMaterialSelfTestSupport.h"

#include "Library/Core/Interfaces/Render/DrawCommand.h"
#include "Library/DebugUI/WorldEditorInternal.h"
#include "Library/Framework/Animation/ModelAnimator.h"
#include "Library/Framework/Asset/AssetManager.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Scene/Scene.h"
#include "Library/Framework/World/WorldSpawner.h"
#include "Library/Framework/World/WorldValidate.h"
#include "Library/Platform/FileSystem.h"

using namespace NAssetTest;

namespace
{
	// 命令を実行せず、モデル材質効果への対応だけを切り替える描画実行先。
	class FModelEffectExecutor final : public IDrawExecutor
	{
	public:
		// モデル材質効果へ対応していると答えるか。
		bool bSupportsEffects = true;

		void Execute( const FDrawSpan& Span ) override { (void)Span; }
		bool SupportsModelMaterialEffects() const override { return bSupportsEffects; }
	};

	// 参照する画像がすべて無いと答える問い合わせ先（モデルだけはある）。
	class FNoImageQuery final : public IWorldAssetQuery
	{
	public:
		bool Exists( const FString& Path ) const override { return Path == "model.mv1"; }
	};

	// 二つの材質を一枚ずつの三角形で持つ静的な面データを作る。
	FStaticModelSurfaceData MakeWorldModelSurface()
	{
		FStaticModelSurfaceData Surface;
		for ( int32 Index = 0; Index < 6; ++Index )
		{
			FMeshVertex Vertex;
			Vertex.Position[0] = static_cast<float32>( Index );
			Vertex.Position[1] = static_cast<float32>( Index % 3 );
			Vertex.Normal[2] = 1.0f;
			Surface.Vertices.Add( Vertex );
		}
		Surface.Indices = { 0, 1, 2, 3, 4, 5 };
		for ( int32 Index = 0; Index < 2; ++Index )
		{
			FStaticModelSurfaceMaterial Material;
			Material.BorrowedDiffuseTexture = 707 + Index;
			Surface.Materials.Add( Material );
			FStaticModelSurfaceSection Section;
			Section.FirstIndex = Index * 3;
			Section.NumIndices = 3;
			Section.MaterialIndex = Index;
			Surface.Sections.Add( Section );
		}
		return Surface;
	}

	// 有効な効果を持つモデルの置き物を作る。
	FWorldObject MakeEffectModelObject( int32 Id, const FString& Path, int32 Material )
	{
		FWorldObject Object;
		Object.Id = Id;
		Object.Name = FString::Printf( "Model%d", Id );
		FWorldModel Model;
		Model.Path = Path;
		Model.EffectMaterial = Material;
		Model.Effect.Material.bEnabled = true;
		Object.Model = Model;
		return Object;
	}

	// 記録した命令のうち、指定した種類の数を数える。
	int32 CountDrawCommands( const FDrawBuffer& Buffer, EDrawCommand Type )
	{
		int32 Count = 0;
		if ( !Buffer.Words.empty() ) ForEachDrawCommand( FDrawSpan{ Buffer.Words.data(), static_cast<int32>( Buffer.Words.size() ) }, [&]( const FDrawCommandView& Command ) { if ( Command.Type == Type ) ++Count; } );
		return Count;
	}

	// 指定した種類・重さの問題の数を数える。
	int32 CountModelIssues( const TArray<FWorldIssue>& Issues, EWorldIssueCode Code, EWorldIssueSeverity Severity )
	{
		int32 Count = 0;
		for ( const FWorldIssue& Issue : Issues ) if ( Issue.Code == Code && Issue.Severity == Severity ) ++Count;
		return Count;
	}

	// 設置の警告に、指定した文章を含むものがあるか調べる。
	bool HasSpawnWarning( const FWorldInstance& Level, const char* Text )
	{
		for ( const FString& Warning : Level.GetReport().Warnings ) if ( Warning.Contains( Text ) ) return true;
		return false;
	}

	// .world の保存と読み込み、検証を確かめる。
	void RunModelMaterialDefinitionTests( FChecker& C )
	{
		C.Group = "world-model-material-definition";
		FWorldDefinition Plain;
		Plain.Objects.Add( MakeEffectModelObject( 1, "model.mv1", 0 ) );
		Plain.Objects[0].Model.GetValue().Effect = FMeshMaterialEffectDefinition();
		const FString PlainText( Plain.ToJson().dump().c_str() );
		C.Check( !Plain.Objects[0].Model.GetValue().HasMaterialEffectSettings() && !PlainText.Contains( "MaterialEffect" ), "a model without effect settings is saved as before" );

		FWorldDefinition Saved;
		Saved.Objects.Add( MakeEffectModelObject( 1, "model.mv1", 1 ) );
		Saved.NextId = 2;
		FWorldModel& SavedModel = Saved.Objects[0].Model.GetValue();
		SavedModel.bEffectTwoSided = true;
		SavedModel.Effect.Duration = 3.5f;
		SavedModel.Effect.bLoop = false;
		SavedModel.Effect.Blend = EDrawBlend::Add;
		FWorldDefinition Loaded;
		TArray<FString> Warnings;
		const bool bLoaded = FWorldDefinition::FromJson( Saved.ToJson(), Loaded, &Warnings );
		const bool bLoadedModel = bLoaded && Loaded.Objects.Num() == 1 && Loaded.Objects[0].Model.IsSet();
		C.Check( bLoadedModel && Warnings.IsEmpty() && Loaded.ToJson() == Saved.ToJson() && Loaded.Objects[0].Model.GetValue().EffectMaterial == 1 && Loaded.Objects[0].Model.GetValue().bEffectTwoSided && Loaded.Objects[0].Model.GetValue().Effect.IsSameAs( SavedModel.Effect ), "the model material effect is saved and loaded back" );

		FWorldDefinition SideOnly = Plain;
		SideOnly.Objects[0].Model.GetValue().bEffectTwoSided = true;
		FWorldDefinition SideOnlyLoaded;
		C.Check( FWorldDefinition::FromJson( SideOnly.ToJson(), SideOnlyLoaded ) && SideOnlyLoaded.Objects.Num() == 1 && SideOnlyLoaded.Objects[0].Model.IsSet() && SideOnlyLoaded.Objects[0].Model.GetValue().bEffectTwoSided, "settings are kept while the effect itself is still the default" );

		// 壊れた値は既定値へ直さず、警告と検証の問題にする。
		for ( const char* Broken : { "[1]", "{ \"Material\": \"first\" }", "{ \"Material\": -1 }" } )
		{
			NlohmannJson Json = Saved.ToJson();
			Json["Objects"][0]["Components"]["Model"]["MaterialEffect"] = NlohmannJson::parse( Broken );
			FWorldDefinition BrokenWorld;
			TArray<FString> BrokenWarnings;
			const bool bBrokenLoaded = FWorldDefinition::FromJson( Json, BrokenWorld, &BrokenWarnings );
			const TArray<FWorldIssue> Issues = NWorld::ValidateWorld( BrokenWorld, nullptr );
			C.Check( bBrokenLoaded && !BrokenWarnings.IsEmpty() && CountModelIssues( Issues, EWorldIssueCode::BadModel, EWorldIssueSeverity::Error ) >= 1, "a broken model material effect is reported: %s", Broken );
		}

		// 有効な効果は、参照する画像とアニメーションの指定も確かめる。
		FNoImageQuery Query;
		FWorldDefinition Referenced;
		Referenced.Objects.Add( MakeEffectModelObject( 1, "model.mv1", 0 ) );
		FWorldModel& ReferencedModel = Referenced.Objects[0].Model.GetValue();
		ReferencedModel.Clip = "Idle";
		ReferencedModel.Effect.Material.bDissolve = true;
		ReferencedModel.Effect.Material.MaskTexture = "mask.png";
		const TArray<FWorldIssue> ReferencedIssues = NWorld::ValidateWorld( Referenced, &Query );
		C.Check( CountModelIssues( ReferencedIssues, EWorldIssueCode::MissingAsset, EWorldIssueSeverity::Error ) == 1 && CountModelIssues( ReferencedIssues, EWorldIssueCode::BadModel, EWorldIssueSeverity::Warning ) == 1, "a missing mask image is an error and an animation clip is a warning" );
		ReferencedModel.Effect.Material.bEnabled = false;
		const TArray<FWorldIssue> DisabledIssues = NWorld::ValidateWorld( Referenced, &Query );
		C.Check( CountModelIssues( DisabledIssues, EWorldIssueCode::MissingAsset, EWorldIssueSeverity::Error ) == 0 && CountModelIssues( DisabledIssues, EWorldIssueCode::BadModel, EWorldIssueSeverity::Warning ) == 0, "a disabled effect asks for no image and gives no warning" );
		ReferencedModel.Effect.Duration = -1.0f;
		C.Check( CountModelIssues( NWorld::ValidateWorld( Referenced, &Query ), EWorldIssueCode::BadModel, EWorldIssueSeverity::Error ) >= 1, "broken values are reported even while the effect is disabled" );
	}

	// 設置した置き物が効果を準備し、できないときは通常のモデル描画になることを確かめる。
	void RunModelMaterialSpawnTests( FChecker& C, CScene& Scene, CAssetManager& Assets, FFakeAssetBackend& Fake, const FString& Path )
	{
		C.Group = "world-model-material-spawn";
		FWorldDefinition World;
		World.Objects.Add( MakeEffectModelObject( 1, Path, 1 ) );
		World.Objects.Add( MakeEffectModelObject( 2, Path, 0 ) );
		World.Objects[1].Model.GetValue().Clip = "Idle";
		World.Objects.Add( MakeEffectModelObject( 3, Path, 5 ) );
		World.Objects.Add( MakeEffectModelObject( 4, Path, 0 ) );
		World.Objects[3].Model.GetValue().Effect.Material.bEnabled = false;
		World.Objects[3].Model.GetValue().bEffectTwoSided = true;

		const size_t GeometryBefore = Fake.ModelMaterialGeometries.size();
		FModelEffectExecutor Executor;
		for ( const bool bSupported : { true, false } )
		{
			Executor.bSupportsEffects = bSupported;
			const int32 CreatesBefore = Fake.NumModelMaterialGeometryCreates;
			FWorldSpawnOptions Options;
			Options.Assets = &Assets;
			Scene.SetDrawExecutor( &Executor );
			FWorldInstance Level = NWorld::Spawn( Scene, World, FWorldBindings(), Options );
			Scene.SetDrawExecutor( nullptr );

			// 番号ごとに、効果の準備の有無と記録した命令を確かめる。
			for ( int32 Id = 1; Id <= 4; ++Id )
			{
				const TSharedPtr<CGameObject> Object = Level.FindById( Id );
				FModelAnimator* Animator = Object.IsValid() ? Object->GetData<FModelAnimator>() : nullptr;
				C.Check( Animator != nullptr, "model %d is placed", Id );
				if ( Animator == nullptr ) continue;
				FDrawBuffer Buffer;
				FDrawContext Draw( Buffer );
				Animator->Record( Draw, FMatrix4x4::Identity );
				const bool bPrepared = bSupported && Id <= 2;
				const bool bEffectDrawn = bSupported && Id == 1;
				C.Check( Animator->GetMaterialEffect().IsPrepared() == bPrepared && CountDrawCommands( Buffer, EDrawCommand::ModelMaterial3D ) == ( bEffectDrawn ? 1 : 0 ) && CountDrawCommands( Buffer, EDrawCommand::Model3D ) == ( bEffectDrawn ? 0 : 1 ), "model %d (effects %s) is drawn as expected", Id, bSupported ? "supported" : "unsupported" );
				Animator->ClearMaterialEffect();
			}
			C.Check( Fake.NumModelMaterialGeometryCreates == CreatesBefore + ( bSupported ? 2 : 0 ), "geometry is made only for the effects that can be used" );
			C.Check( HasSpawnWarning( Level, "animation clip" ) && HasSpawnWarning( Level, "material 5" ) && HasSpawnWarning( Level, "material 1" ) != bSupported, "the reason for a normal model is warned (effects %s)", bSupported ? "supported" : "unsupported" );
			Level.Despawn();
			Assets.Tick( 0.0f );
			C.Check( Fake.ModelMaterialGeometries.size() == GeometryBefore, "clearing the effects returns their geometry" );
		}
	}

	// エディタの視界が、設定が変わったときだけ効果を作り直し、不要になれば手放すことを確かめる。
	void RunModelMaterialPreviewTests( FChecker& C, CAssetManager& Assets, FFakeAssetBackend& Fake, const FString& Path )
	{
		C.Group = "world-model-material-preview";
		// 視界は、動いている描画実行先で準備する。対応していない環境では、通常のモデル描画を確かめる。
		const IDrawExecutor* Executor = GetAppSubsystem<IDrawExecutor>();
		const bool bSupported = Executor != nullptr && Executor->SupportsModelMaterialEffects();
		const size_t GeometryBefore = Fake.ModelMaterialGeometries.size();

		FWorldEditorState State;
		State.AssetInfo = MakeUnique<FAssetEditorInfo>( Assets );
		C.Check( State.AssetInfo->GetModelMaterialCount( Path ) == 2 && State.AssetInfo->GetModelMaterialCount( FString() ) == -1, "the editor reads the number of materials" );

		FWorldObject Object = MakeEffectModelObject( 1, Path, 0 );
		// 一回分の視界の記録と掃除を行い、効果の命令で描いたかを返す。
		const auto RecordOnce = [&]( bool& bDrawnOnce )
		{
			FDrawBuffer Buffer;
			FDrawContext Draw( Buffer );
			TSet<int32> Seen;
			const bool bDrawn = NWorldEditorUI::RecordModelObject( State, Object, FTransform::Identity, Draw, Object.Id, Seen );
			NWorldEditorUI::PruneModelEffectViews( State, Seen );
			Assets.Tick( 0.0f );
			const int32 Effects = CountDrawCommands( Buffer, EDrawCommand::ModelMaterial3D );
			bDrawnOnce = bDrawn && Effects + CountDrawCommands( Buffer, EDrawCommand::Model3D ) == 1;
			return Effects == 1;
		};

		bool bDrawnOnce = false;
		const int32 CreatesBefore = Fake.NumModelMaterialGeometryCreates;
		bool bEffect = RecordOnce( bDrawnOnce );
		C.Check( bDrawnOnce && bEffect == bSupported, "the viewport draws the model once, with the effect when it can" );
		bEffect = RecordOnce( bDrawnOnce );
		const int32 CreatesAfterTwice = Fake.NumModelMaterialGeometryCreates;
		C.Check( bDrawnOnce && bEffect == bSupported && CreatesAfterTwice == CreatesBefore + ( bSupported ? 1 : 0 ), "the same settings are prepared only once" );
		NWorldEditorUI::UpdateModelEffectPreviews( State, 0.25f );
		const FWorldEditorState::FModelEffectView* View = State.ModelEffectViews.Find( Object.Id );
		C.Check( View != nullptr && ( View->Renderer.GetEffectTime() > 0.0 ) == bSupported, "the preview clock advances" );
		Object.Model.GetValue().EffectMaterial = 1;
		bEffect = RecordOnce( bDrawnOnce );
		C.Check( bDrawnOnce && bEffect == bSupported && Fake.NumModelMaterialGeometryCreates == CreatesAfterTwice + ( bSupported ? 1 : 0 ), "another material is prepared again" );
		C.Check( Fake.ModelMaterialGeometries.size() == GeometryBefore + ( bSupported ? 1 : 0 ), "the replaced geometry is returned" );
		Object.Model.GetValue().Clip = "Idle";
		bEffect = RecordOnce( bDrawnOnce );
		C.Check( bDrawnOnce && !bEffect && State.ModelEffectViews.Find( Object.Id ) == nullptr && Fake.ModelMaterialGeometries.size() == GeometryBefore, "with an animation clip the normal model is drawn and the effect is dropped" );
		State.ModelEffectViews.Empty();
		Assets.Tick( 0.0f );
	}
}

void NWorldTest::RunModelMaterialWorldTests( FChecker& C, CScene& Scene, CAssetManager& Assets, FFakeAssetBackend& Fake, const FString& Dir )
{
	RunModelMaterialDefinitionTests( C );

	C.Group = "world-model-material-spawn";
	// ほかのテストに影響しないよう、偽バックエンドの設定を退避する。
	const bool bOldSurfaceSupport = Fake.bSupportStaticModelSurface;
	const bool bOldGeometrySupport = Fake.bSupportModelMaterialGeometry;
	const FStaticModelSurfaceData OldSurface = Fake.StaticModelSurfaceData;
	const FFakeAssetBackend::FModelData OldModelData = Fake.NextModelData;
	Fake.bSupportStaticModelSurface = true;
	Fake.bSupportModelMaterialGeometry = true;
	Fake.StaticModelSurfaceData = MakeWorldModelSurface();
	Fake.NextModelData = { { "Idle" }, { 60.0f } };

	const FString Path = "model-material-world/model.mv1";
	const bool bWritten = NFileSystem::EnsureDirectory( Dir / "model-material-world" ) && WriteFileText( Dir / Path, "fake static model" );
	C.Check( bWritten, "the model used by the material effect tests is written" );
	if ( bWritten )
	{
		RunModelMaterialSpawnTests( C, Scene, Assets, Fake, Path );
		RunModelMaterialPreviewTests( C, Assets, Fake, Path );
	}

	Fake.bSupportStaticModelSurface = bOldSurfaceSupport;
	Fake.bSupportModelMaterialGeometry = bOldGeometrySupport;
	Fake.StaticModelSurfaceData = OldSurface;
	Fake.NextModelData = OldModelData;
}
