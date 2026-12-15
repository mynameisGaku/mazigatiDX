#include "WorldRender.h"
#include "WorldPostProcess.h"

#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Material/MaterialSubsystem.h"
#include "Library/Framework/Material/Material.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Math/MathUtils.h"

#include "Library/Core/Types/Callable.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Core/Types/Utility.h"
#include "Library/Framework/World/Mesh/EditMeshBuild.h"


#include "Library/Core/Collection/Map.h"
#include "Library/Framework/Render/Draw/DrawMaterialMesh.h"
#include "Library/Framework/Render/Mesh/MeshGeometryChunk.h"
#include "Library/Framework/Render/Mesh/MeshSurface.h"
#include "Library/Framework/Render/Types/ShaderVertex.h"
#include "Library/Framework/Render/MaterialEffect/MeshMaterialEffectResources.h"

namespace
{
	// 材質の範囲が一枚の平面か調べる。斜めの板も扱い、面積のない三角形は基準にしない。
	bool IsPlanarGlass( TArrayView<const FShaderVertex3D> Points, TArrayView<const uint32> Triangles, const FVector3& Extent )
	{
		const float32 Scale = NMath::Max( Extent.x, NMath::Max( Extent.y, Extent.z ) ); // 元の大きさに左右されないよう半幅を 1 とする。
		if ( !( Scale > 0.0f ) )
		{
			return false;
		}
		FVector3 Origin = FVector3::Zero; // 面積が最大の三角形の一つの頂点。
		FVector3 Normal = FVector3::Zero; // 細長い三角形の丸め誤差を避けて基準面を決める。
		for ( int32 Index = 0; Index < Triangles.Num(); Index += 3 )
		{
			const FVector3 A = Points[static_cast<int32>( Triangles[Index] )].Position; // 添字は形状を組み立てるときに検査済み。
			const FVector3 AB = ( Points[static_cast<int32>( Triangles[Index + 1] )].Position - A ) / Scale; // 基準候補の一辺。
			const FVector3 AC = ( Points[static_cast<int32>( Triangles[Index + 2] )].Position - A ) / Scale; // 同じ頂点から出るもう一辺。
			const FVector3 Cross = FVector3::Cross( AB, AC ); // 長さは三角形の面積の二倍。
			if ( Cross.LengthSquared() > Normal.LengthSquared() )
			{
				Origin = A;
				Normal = Cross;
			}
		}
		const float32 Length = Normal.Length(); // 高さの比較に使う法線の長さ。
		if ( !( Length > 0.0f ) )
		{
			return false;
		}
		const float32 Tolerance = Length * ( 16.0f * TNumericLimits<float32>::Epsilon() ); // 面からのずれは浮動小数点の丸め幅だけ許す。
		for ( const auto& Point : Points )
		{
			if ( NMath::Abs( FVector3::Dot( Normal, ( Point.Position - Origin ) / Scale ) ) > Tolerance )
			{
				return false;
			}
		}
		return true;
	}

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

FMaterialSceneState NWorld::MakeSurfaceScene( const FWorldEnvironment& Environment, const FCamera& Camera, int32 Width, int32 Height, float32 Time )
{
	FMaterialSceneState Scene; // ビューポートとプレイで同じカメラと照明の単位を使う。
	Scene.SetCamera( Camera, FCameraViewport{ Width, Height } );
	Scene.Time = Time;
	const FLight Sun = MakeSunLight( Environment ); // 照度からの変換を通常のメッシュと共有する。
	const FLight Sky = MakeSkyLight( Environment ); // 空からの拡散光と地面からの照り返し。
	Scene.LightDirection = Sun.Direction;
	Scene.LightColor = FVector3( Sun.Diffuse.r, Sun.Diffuse.g, Sun.Diffuse.b );
	Scene.SkyColor = FVector3( Sky.Diffuse.r, Sky.Diffuse.g, Sky.Diffuse.b );
	Scene.AmbientColor = FVector3( Sky.Ambient.r, Sky.Ambient.g, Sky.Ambient.b );
	Scene.GroundColor = Scene.AmbientColor * 0.25f;
	return Scene;
}

bool NWorld::CanApplyMeshSurface( const CMaterial& Material )
{
	const auto& Program = Material.GetProgram(); // 背景を読む表面は不透明な物体の描画を終えた後にだけ使える。
	const bool bNeedsScene = Program.bUsesOpaqueDepth || Program.bUsesGlassTransmission; // 水とガラスに必要な入力。
	return Material.IsValid() && Material.GetDomain() == EMaterialDomain::Surface && ( !bNeedsScene || Material.GetDefinition().SurfaceBlend == EMaterialSurfaceBlend::Translucent );
}

TSharedPtr<const FMeshSurface> NWorld::MakeMeshSurface( TArrayView<const FMeshVertex> Vertices, TArrayView<const uint32> Indices, const FString& Path )
{
	if ( Path.IsEmpty() || !IsValidMaterialAssetPath( Path ) || Indices.IsEmpty() || Indices.Num() % 3 != 0 )
	{
		return nullptr;
	}
	auto* Materials = GetAppSubsystem<CMaterialSubsystem>(); // 読み込みと再利用は既存のマテリアル管理に任せる。
	auto Material = Materials ? Materials->LoadMaterial( Path ) : TSharedPtr<CMaterial>(); // 同じパスの定義をスロット間で共有する。
	if ( !Material || !CanApplyMeshSurface( *Material ) )
	{
		return nullptr;
	}
	bool bReady = false; // ガラスは全周画像を使う版を優先し、同梱の生成ソースが一致すれば再コンパイルを省く。
	if ( Material->GetProgram().bUsesGlassTransmission )
	{
		if ( auto* Assets = GetAppSubsystem<CAssetSubsystem>() )
		{
			FMaterialHlslFeatures Features; // 反射画像を利用するガラスの版。
			Features.bEnvironmentMap = true;
			const auto File = Assets->ResolvePath( "Engine:/Shaders/Material/GlassStudio.ps5.gxshader" ); // ファイルがない場合は通常の生成を使う。
			bReady = Material->PrepareSurfaceShaderVariant( Features, File.Get( FString() ) );
		}
	}
	if ( !bReady && !Material->PrepareShaders() )
	{
		return nullptr;
	}

	// 材質の数だけ全モデルを複製しない。この範囲の三角形が参照した頂点だけを取り出す。
	TMap<uint32, uint32> LocalIndices; // 元の頂点番号から、この範囲の番号への対応。
	TArray<FShaderVertex3D> Points; // 位置・法線と UV は元のまま渡す。
	TArray<uint32> Triangles; // 面の並びは描画と選択で同じ。
	FVector3 MinPoint = FVector3::Zero; // この範囲で最初に参照した頂点から広げる。
	FVector3 MaxPoint = FVector3::Zero; // 他の材質の頂点は含めない。
	Triangles.Reserve( Indices.Num() );
	for ( const uint32 Source : Indices )
	{
		if ( Source >= static_cast<uint32>( Vertices.Num() ) )
		{
			return nullptr;
		}
		if ( const auto* Existing = LocalIndices.Find( Source ) )
		{
			Triangles.Add( *Existing );
			continue;
		}
		const auto& V = Vertices[static_cast<int32>( Source )]; // 頂点色を読む材質には元の色も渡す。
		const uint32 Local = static_cast<uint32>( Points.Num() ); // 初めて使う頂点の格納先。
		LocalIndices.Add( Source, Local );
		Triangles.Add( Local );
		const FVector3 Position( V.Position[0], V.Position[1], V.Position[2] ); // 配置の行列を掛ける前の位置。
		MinPoint = Local == 0 ? Position : FVector3::Min( MinPoint, Position );
		MaxPoint = Local == 0 ? Position : FVector3::Max( MaxPoint, Position );
		Points.Add( FShaderVertex3D::Make( Position, FVector3( V.Normal[0], V.Normal[1], V.Normal[2] ), FColor32( V.Color[0], V.Color[1], V.Color[2], V.Color[3] ), V.U, V.V ) );
	}
	auto Result = MakeShared<FMeshSurface>(); // 16 ビットの添字や命令長の上限を超えるときは三角形単位で分割する。
	Result->Geometry = FShaderMeshSnapshot::Create( Points, Triangles );
	if ( !Result->Geometry.IsValid() )
	{
		return nullptr;
	}
	Result->LocalCenter = MinPoint * 0.5f + MaxPoint * 0.5f;
	Result->LocalExtent = MaxPoint * 0.5f - MinPoint * 0.5f;
	const auto& Program = Material->GetProgram(); // 頂点を動かす材質の形状は読み込み時には確定しない。
	Result->bPlanarGlass = Program.bUsesGlassTransmission && !Program.bUsesWorldPositionOffset && IsPlanarGlass( Points, Triangles, Result->LocalExtent );
	Result->Material = MoveTemp( Material );
	return Result;
}

void NWorld::RecordPlacedMesh( FDrawContext& Draw, const FMeshRenderer& Mesh, const FTransform& World, CMeshSurfacePass* Scene )
{
	if ( !Mesh.bVisible || !Mesh.IsValid() )
	{
		return;
	}
	// 負の軸が奇数なら面の頂点順も逆になる。両面材質は各描画命令が個別に除去を解除する。
	const bool bMirrored = ( ( World.Scale.x < 0.0f ) != ( World.Scale.y < 0.0f ) ) != ( World.Scale.z < 0.0f ); // 縮尺の積が丸めで 0 になる場合も符号を保つ。
	const EDrawCulling Outside = bMirrored ? EDrawCulling::FrontFaces : EDrawCulling::BackFaces; // 薄い箱の裏面で表面を上書きさせない。
	const EDrawCulling Previous = Draw.GetCulling(); // 後続のモデルやエフェクトの設定。
	if ( Previous != Outside )
	{
		Draw.Culling( Outside );
	}
	// 一軸だけ 0 のときは法線の逆変換が定まらない。描画に限り、平面になる直前の向きで光を当てる。
	const FVector3& Scale = World.Scale; // 保存値や物理形状の寸法は変更しない。
	if ( Scale.x == 0.0f || Scale.y == 0.0f || Scale.z == 0.0f )
	{
		FTransform Surface = World; // 残る二軸のうち短い方の丸め幅を使う。二軸以上が 0 なら面はできない。
		const auto Limit = []( float32 A, float32 B ) { return NMath::Min( NMath::Abs( A ), NMath::Abs( B ) ) * TNumericLimits<float32>::Epsilon(); };
		if ( Scale.x == 0.0f )
		{
			Surface.Scale.x = Limit( Scale.y, Scale.z );
		}
		else if ( Scale.y == 0.0f )
		{
			Surface.Scale.y = Limit( Scale.x, Scale.z );
		}
		else
		{
			Surface.Scale.z = Limit( Scale.x, Scale.y );
		}
		Mesh.Record( Draw, Surface, Scene );
	}
	else
	{
		Mesh.Record( Draw, World, Scene );
	}
	if ( Previous != Outside )
	{
		Draw.Culling( Previous );
	}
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
		if ( !Material.MaterialAsset.IsEmpty() )
		{
			Draw.Surface = MakeMeshSurface( Build.Vertices, TArrayView<const uint32>( Build.Indices.GetData() + Batch.StartIndex, Batch.NumIndices ), Material.MaterialAsset );
		}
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

namespace
{
	// 地平線からの高さと空の明るさから、傾きに依存しない帯の色を求める。
	FColor32 SkyColor( float32 Altitude, float32 Gain )
	{
		const float32 T = NMath::Clamp( NMath::Abs( Altitude ) * 0.94f, 0.0f, 1.0f ); // 地平線から離れるほど空または地面の色に近づける。
		const auto Channel = [&]( float32 Haze, float32 Sky, float32 Ground )
		{
			return static_cast<uint8>( NMath::Clamp( Gain * NMath::Lerp( Haze, Altitude > 0.0f ? Sky : Ground, T ), 0.0f, 255.0f ) );
		};
		return FColor32( Channel( 87, 35, 21 ), Channel( 108, 67, 29 ), Channel( 135, 110, 41 ) ); // 遠景の青灰色から上下へ連続して変化させる。
	}
}

void NWorld::DrawSky( FDrawContext& Draw, const FWorldEnvironment& Environment, int32 Width, int32 Height, const FCamera& Camera )
{
	if ( Width <= 0 || Height <= 0 || !Camera.IsValid() )
	{
		return;
	}
	const float32 ForwardY = Camera.GetForward().y; // 光軸が向く高さ。
	const float32 RightY = Camera.GetRight().y / Camera.HorizontalStretch; // 画面右へ進むときの高さの変化。
	const float32 UpY = Camera.GetUpVector().y; // 上下反転したときは負になる。
	const float32 Length = NMath::Sqrt( RightY * RightY + UpY * UpY ); // 画面に投影した鉛直方向の長さ。
	if ( Length < 1.0e-6f || ( NMath::Abs( RightY ) < 1.0e-6f && UpY >= 0.0f && Camera.ScreenOffset.y == 0.0f ) )
	{
		DrawSky( Draw, Environment, Width, Height, ForwardY, Camera.FovY );
		return;
	}
	const FVector2 Down( -RightY / Length, UpY / Length ); // 画面では下向きが正の Y。
	const FVector2 Center( Width * 0.5f, Height * 0.5f ); // 描画先の中心。
	const float32 Radius = NMath::Abs( Down.x ) * Center.x + NMath::Abs( Down.y ) * Center.y + 1.0f; // 角まで覆い、整数への丸め分も確保する。
	const float32 Span = NMath::Abs( Down.y ) * Center.x + NMath::Abs( Down.x ) * Center.y + 1.0f; // 地平線に平行な半幅。
	const FVector2 Side( Down.y * Span, -Down.x * Span ); // 帯の中央から右端への移動量。
	const float32 Slope = NMath::Tan( Camera.FovY * 0.5f ) / Center.y; // 一画素分の視線の変化。
	const float32 MidY = ForwardY + ( UpY * Camera.ScreenOffset.y - RightY * Camera.ScreenOffset.x ) * Slope; // レンズのずれを反映した画面中央の高さ。
	const float32 Gain = NMath::Clamp( 0.65f + Environment.SkyLight * 1.25f, 0.0f, 1.45f ); // 通常の空と同じ明るさ。
	const int32 Bands = NMath::Min( NMath::RoundToInt( Radius * 2.0f ), 128 ); // 一画素より細い帯を避ける。
	FVector2 Top = Center - Down * Radius; // 前の帯の下辺をそのまま次の上辺に使う。
	for ( int32 Band = 0; Band < Bands; ++Band )
	{
		const float32 Offset = Radius * ( 2.0f * ( Band + 1 ) / Bands - 1.0f ); // 画面中心から下辺までの距離。
		const FVector2 Bottom = Center + Down * Offset; // 次の共通辺の中心。
		const float32 Altitude = MidY - ( Offset - Radius / Bands ) * Length * Slope; // 帯の中央を通る視線の高さ。
		Draw.Quad( NMath::RoundToInt( Top.x - Side.x ), NMath::RoundToInt( Top.y - Side.y ), NMath::RoundToInt( Top.x + Side.x ), NMath::RoundToInt( Top.y + Side.y ), NMath::RoundToInt( Bottom.x + Side.x ), NMath::RoundToInt( Bottom.y + Side.y ), NMath::RoundToInt( Bottom.x - Side.x ), NMath::RoundToInt( Bottom.y - Side.y ), SkyColor( Altitude, Gain ) );
		Top = Bottom;
	}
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
		Draw.Box( 0, Height * Band / Bands, Width, Height * ( Band + 1 ) / Bands, SkyColor( Altitude, Gain ) );
	}
}

bool NWorld::PushViewTarget( FDrawContext& Draw, const TSharedPtr<IImage>& Target, const FWorldEnvironment& Environment, uint32 ViewId )
{
	// 固定に戻ったときも視点を伝えて、このカメラの順応だけをリセットする。
	if ( ViewId != 0 || Environment.bOverrideExposure || Environment.Exposure.IsAutomatic() )
	{
		return Draw.PushTargetWithExposure( Target, Environment.Exposure, ViewId, Environment.bOverrideBloom ? &Environment.Bloom : nullptr );
	}
	return Environment.bOverrideBloom ? Draw.PushTargetWithBloom( Target, Environment.Bloom ) : Draw.PushTarget( Target );
}

bool NWorld::DrawWorldPostProcess( FDrawContext& Draw, const FWorldEnvironment& Environment, const TSharedPtr<IImage>& Scene, TSharedPtr<CMaterial>& InOutMaterial, int32 Width, int32 Height )
{
	if ( !HasPostProcess( Environment ) || !Scene || Width <= 0 || Height <= 0 )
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
