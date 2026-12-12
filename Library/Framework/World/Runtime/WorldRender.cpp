#include "WorldRender.h"

#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Material/MaterialSubsystem.h"
#include "Library/Framework/Material/Material.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Math/MathUtils.h"

#include "Library/Core/Types/Callable.h"
#include "Library/Core/Types/Utility.h"
#include "Library/Framework/World/Mesh/EditMeshBuild.h"


#include "Library/Core/Collection/Map.h"
#include "Library/Framework/Render/Draw/DrawMaterialMesh.h"
#include "Library/Framework/Render/Mesh/MeshGeometryChunk.h"
#include "Library/Framework/Render/MaterialEffect/MeshMaterialEffectResources.h"

namespace
{
	// 画像をMake時に一度だけ読み、再生中に使える状態なら保持する。
	TSharedPtr<CTexture> LoadReadyMeshEffectTexture( const TCallable<TSharedPtr<CTexture>( const FString& )>& LoadTexture, const FString& Path )
	{
		if ( !LoadTexture || Path.IsEmpty() )
		{
			return nullptr;
		}
		TSharedPtr<CTexture> Texture = LoadTexture( Path );
		return Texture.IsValid() && Texture->IsReady() && Texture->GetHandle() >= 0 ? Texture : TSharedPtr<CTexture>();
	}

	// 一つの元slotを、三角形境界を保つ最大1024頂点・3072 indexの列へ分ける。
	bool BuildMeshEffectChunks( const FEditMeshBuild& Build, const FEditMeshBatch& Batch, FMeshMaterialEffectResources& Resources )
	{
		if ( Batch.StartIndex < 0 || Batch.NumIndices < 3 || Batch.NumIndices % 3 != 0 || Batch.StartIndex > Build.Indices.Num() - Batch.NumIndices )
		{
			return false;
		}
		// 現在の材質batchだけを共通上限制約で分割した作業結果。
		TArray<FMeshGeometryChunk> Chunks;
		if ( !NMeshGeometry::BuildChunks( TArrayView<const FMeshVertex>( Build.Vertices ), TArrayView<const uint32>( Build.Indices.GetData() + Batch.StartIndex, Batch.NumIndices ), Chunks ) )
		{
			return false;
		}
		Resources.Chunks = MoveTemp( Chunks );
		return !Resources.Chunks.IsEmpty();
	}

	// enabled distortionで正の曲線値がある場合だけ専用画像を要求する。
	bool MeshEffectNeedsDistortionTexture( const FEffectUVDistortionDefinition& Distortion )
	{
		if ( !Distortion.bEnabled )
		{
			return false;
		}
		for ( const FEffectScalarCurve::FKey& Key : Distortion.Strength.Keys )
		{
			if ( Key.Value > 0.0f )
			{
				return true;
			}
		}
		return false;
	}

	// 一つのeffect slotを資源・設定・全chunkまで完成させてから返す。
	TSharedPtr<const FMeshMaterialEffectResources> BuildMeshEffectResources( const FEditMeshBuild& Build, const FEditMeshBatch& Batch, const FEditMeshMaterial& Material, const TCallable<TSharedPtr<CTexture>( const FString& )>& LoadTexture )
	{
		const FMeshMaterialEffectDefinition& Definition = Material.Effect;
		if ( !Definition.Material.bEnabled || !Definition.IsValidSettings() )
		{
			return nullptr;
		}
		const FString SourcePath = Material.Texture.IsEmpty() ? FString( "Effects/material_white.tga" ) : Material.Texture;
		TSharedPtr<CTexture> SourceTexture = LoadReadyMeshEffectTexture( LoadTexture, SourcePath );
		if ( !SourceTexture.IsValid() )
		{
			return nullptr;
		}
		TSharedPtr<CTexture> MaskTexture;
		if ( Definition.Material.bDissolve && !Definition.Material.MaskTexture.IsEmpty() )
		{
			MaskTexture = LoadReadyMeshEffectTexture( LoadTexture, Definition.Material.MaskTexture );
			if ( !MaskTexture.IsValid() )
			{
				return nullptr;
			}
		}
		TSharedPtr<CTexture> DistortionTexture;
		if ( MeshEffectNeedsDistortionTexture( Definition.Material.Distortion ) )
		{
			DistortionTexture = LoadReadyMeshEffectTexture( LoadTexture, Definition.Material.Distortion.Texture );
			if ( !DistortionTexture.IsValid() )
			{
				return nullptr;
			}
		}
		TSharedPtr<FMeshMaterialEffectResources> Resources = MakeShared<FMeshMaterialEffectResources>();
		Resources->Definition = Definition;
		Resources->Texture = MoveTemp( SourceTexture );
		Resources->MaskTexture = MoveTemp( MaskTexture );
		Resources->DistortionTexture = MoveTemp( DistortionTexture );
		Resources->TextureHandle = Resources->Texture->GetHandle();
		Resources->MaskTextureHandle = Resources->MaskTexture.IsValid() ? Resources->MaskTexture->GetHandle() : -1;
		Resources->DistortionTextureHandle = Resources->DistortionTexture.IsValid() ? Resources->DistortionTexture->GetHandle() : -1;
		Resources->bTwoSided = Material.bTwoSided;
		if ( Resources->TextureHandle < 0 || ( Resources->MaskTexture.IsValid() && Resources->MaskTextureHandle < 0 ) || ( Resources->DistortionTexture.IsValid() && Resources->DistortionTextureHandle < 0 ) || !BuildMeshEffectChunks( Build, Batch, *Resources ) )
		{
			return nullptr;
		}
		return Resources;
	}
}

EDrawQuadOrient NWorld::ToQuadOrient( EWorldBillboardMode Mode )
{
	switch ( Mode )
	{
	case EWorldBillboardMode::Camera: return EDrawQuadOrient::Camera;
	case EWorldBillboardMode::CameraY: return EDrawQuadOrient::CameraY;
	case EWorldBillboardMode::World: return EDrawQuadOrient::Fixed;
	}
	return EDrawQuadOrient::Camera;
}

FBillboard NWorld::MakeBillboard( const FWorldBillboard& Spec, const TSharedPtr<CTexture>& Texture, bool* OutRectApplied )
{
	FBillboard Board;
	Board.Texture = Texture;
	Board.Size = Spec.Size;
	Board.Pivot = Spec.Pivot;
	Board.Orient = ToQuadOrient( Spec.Mode );
	Board.Tint = Spec.Tint;
	Board.bFlipX = Spec.bFlipX;
	Board.bFlipY = Spec.bFlipY;
	if ( OutRectApplied != nullptr )
	{
		*OutRectApplied = true;
	}
	if ( Spec.bUseRect && !Board.SetRect( Spec.RectX, Spec.RectY, Spec.RectWidth, Spec.RectHeight ) && OutRectApplied != nullptr )
	{
		*OutRectApplied = false;
	}
	return Board;
}

FMeshRenderer NWorld::MakeMeshRenderer( const FEditMesh& Mesh, const TCallable<TSharedPtr<CTexture>( const FString& )>& LoadTexture )
{
	FMeshRenderer Renderer;
	// 同一mesh内でsource・mask・noiseが同じ画像を指す場合に一度だけ読むcache。
	TMap<FString, TSharedPtr<CTexture>> LoadedTextures;
	// 既存画像描画とeffect資源準備が同じTexture objectを共有する窓口。
	const auto LoadOnce = [&LoadTexture, &LoadedTextures]( const FString& Path )
	{
		// 同一asset pathで前に得た共有texture。
		if ( const TSharedPtr<CTexture>* Existing = LoadedTextures.Find( Path ) )
		{
			return *Existing;
		}
		// loaderが返したtextureを通常描画とeffect準備で共有する値。
		TSharedPtr<CTexture> Loaded = LoadTexture ? LoadTexture( Path ) : TSharedPtr<CTexture>();
		LoadedTextures.Add( Path, Loaded );
		return Loaded;
	};
	const FEditMeshBuild Build = NEditMesh::BuildRenderMesh( Mesh );
	if ( Build.Indices.IsEmpty() )
	{
		return Renderer;
	}
	Renderer.Buffer = CMeshBuffer::Create( TArrayView<const FMeshVertex>( Build.Vertices ), TArrayView<const uint32>( Build.Indices ) );
	if ( !Renderer.Buffer.IsValid() )
	{
		return Renderer;
	}
	for ( const FEditMeshBatch& Batch : Build.Batches )
	{
		const FEditMeshMaterial& Material = Mesh.GetMaterial( Batch.Material );
		FMeshDrawBatch Draw;
		Draw.StartIndex = Batch.StartIndex;
		Draw.NumIndices = Batch.NumIndices;
		Draw.bTwoSided = Material.bTwoSided;
		if ( !Material.Texture.IsEmpty() && LoadTexture )
		{
			Draw.Texture = LoadOnce( Material.Texture );
		}
		Draw.bEffectRequested = Material.Effect.Material.bEnabled;
		if ( Draw.bEffectRequested )
		{
			Draw.EffectState = FMeshDrawBatch::EEffectPlaybackState::Playing;
			Draw.EffectResources = BuildMeshEffectResources( Build, Batch, Material, LoadOnce );
		}
		Renderer.Batches.Add( Draw );
	}
	return Renderer;
}

FLight NWorld::MakeSunLight( const FWorldEnvironment& Environment )
{
	const float32 Yaw = NMath::ToRadians( Environment.SunYaw ); // 水平面での光の進行方向。正の Z から X へ測る。
	const float32 Elevation = NMath::ToRadians( Environment.SunElevation ); // 水平面から上に測った太陽の角度。
	const float32 Horizontal = NMath::Cos( Elevation ); // 水平面に投影した長さ。
	const FVector3 Direction( Horizontal * NMath::Sin( Yaw ), -NMath::Sin( Elevation ), Horizontal * NMath::Cos( Yaw ) ); // 光源から地面へ向かう単位ベクトル。
	return FLight::MakeDirectionalLux( Direction, Environment.SunLux, FColor( 1.0f, 0.96f, 0.88f ) );
}

FLight NWorld::MakeSkyLight( const FWorldEnvironment& Environment )
{
	const float32 Strength = Environment.SkyLight; // 太陽とは別に決める空の明るさ。
	FLight Sky = FLight::MakeDirectionalLux( FVector3( 0.65f, 0.3f, -0.7f ).Normalized(), Strength * 100000.0f, FColor( 0.76f, 0.86f, 1.0f ) ); // 暗い側に空の色を足す。
	Sky.Ambient = FColor( Strength * 0.72f, Strength * 0.84f, Strength, 1.0f );
	Sky.Specular = FColor::Black;
	Sky.ShadowMapSlots = 0;
	return Sky;
}

void NWorld::DrawSky( FDrawContext& Draw, const FWorldEnvironment& Environment, int32 Width, int32 Height, float32 ForwardY, float32 FovY )
{
	if ( Width <= 0 || Height <= 0 )
	{
		return;
	}
	const float32 Horizon = NMath::Sqrt( NMath::Max( 1.0f - ForwardY * ForwardY, 0.0f ) ) * NMath::Tan( FovY * 0.5f ); // 投影面の縦方向がワールドの高さに寄与する量。
	const float32 Gain = NMath::Clamp( 0.65f + Environment.SkyLight * 1.25f, 0.0f, 1.45f ); // 空の明るさを背景にも反映する。
	const int32 Bands = NMath::Min( Height, 128 ); // 隣り合う帯の色差を小さく保つ。
	for ( int32 Band = 0; Band < Bands; ++Band )
	{
		const float32 Y = 1.0f - ( 2.0f * Band + 1.0f ) / Bands; // 投影面での帯の中央。
		const float32 Altitude = ForwardY + Y * Horizon; // 見ている方向の地平線からの高さ。
		const float32 T = NMath::Clamp( NMath::Abs( Altitude ) * 0.94f, 0.0f, 1.0f ); // 地平線から離れるほど空または地面の色に近づける。
		const auto Channel = [&]( float32 Haze, float32 Sky, float32 Ground )
		{
			return static_cast<uint8>( NMath::Clamp( Gain * NMath::Lerp( Haze, Altitude > 0.0f ? Sky : Ground, T ), 0.0f, 255.0f ) );
		};
		const FColor32 Color( Channel( 87, 35, 21 ), Channel( 108, 67, 29 ), Channel( 135, 110, 41 ) ); // 遠景の青灰色から上下へ連続して変化させる。
		Draw.Box( 0, Height * Band / Bands, Width, Height * ( Band + 1 ) / Bands, Color );
	}
}

bool NWorld::DrawWorldPostProcess( FDrawContext& Draw, const FWorldEnvironment& Environment, const TSharedPtr<IImage>& Scene, TSharedPtr<CMaterial>& InOutMaterial, int32 Width, int32 Height )
{
	if ( !Environment.bEnabled || !Environment.bPostProcess || !Scene || Width <= 0 || Height <= 0 || ( Environment.ExposureEV == 0.0f && Environment.Desaturation == 0.0f && Environment.Vignette == 0.0f ) )
	{
		return false;
	}
	if ( !InOutMaterial )
	{
		CMaterialSubsystem* Materials = GetAppSubsystem<CMaterialSubsystem>(); // グラフは共有し、各画面のパラメーターは分離する。
		if ( !Materials )
		{
			return false;
		}
		const auto Parent = Materials->LoadMaterial( "Engine:/Materials/PostProcess/WorldColor.gxmaterial" ); // 色補正を一度の描画にまとめた材質。
		if ( !Parent || !Parent->IsValid() )
		{
			return false;
		}
		InOutMaterial = CMaterial::CreateInstance( Parent );
	}
	if ( !InOutMaterial || !InOutMaterial->SetScalar( "Exposure", NMath::Pow( 2.0f, Environment.ExposureEV ) ) || !InOutMaterial->SetScalar( "Vignette", Environment.Vignette ) || !InOutMaterial->SetScalar( "Desaturation", Environment.Desaturation ) )
	{
		return false;
	}
	const FMaterialFrameState Frame{}; // 画面の色だけを読むため、時刻と深度には依存しない。
	return InOutMaterial->DrawPostProcess( Draw, 0.0f, 0.0f, static_cast<float32>( Width ), static_cast<float32>( Height ), Scene, TSharedPtr<IImage>(), Frame );
}
