// SPDX-License-Identifier: MIT
#include "Source/Materials/MaterialGlassScene.h"

#include "Library/Core/Interfaces/Render/IDrawExecutor.h"
#include "Library/Core/Log/Log.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Engine/BackendInfo.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Material/MaterialSubsystem.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Source/Common/ShaderMeshes.h"

DEFINE_LOG_CATEGORY_STATIC( LogMaterialGlass, Log )

namespace
{
	constexpr int32 ViewWidth = 1280; // 画面に表示する寸法。
	constexpr int32 ViewHeight = 640; // 上の80画素はサンプル名と説明に使う。
	constexpr int32 EdgeMargin = 192; // 屈折が表示範囲を外れても参照できる不透明色と深度を持つ。
	constexpr int32 RenderWidth = ViewWidth + EdgeMargin * 2;
	constexpr int32 RenderHeight = ViewHeight + EdgeMargin * 2;

	// 撮影用の面光源を模した全周画像を一度だけ作る。小さく柔らかい縁と大きな縦長の映り込みを持つ。
	TSharedPtr<CMaterialEnvironmentMap> CreateStudio( CAssetSubsystem& Assets )
	{
		constexpr int32 Width = 512, Height = 256; // 光源の輪郭を残したまま粗さ別に前計算できる寸法。
		FPixelImage Panorama( Width, Height, FColor32::Black ); // 上端が真上、中央がカメラ奥に当たる。
		for ( int32 Y = 0; Y < Height; ++Y )
		{
			for ( int32 X = 0; X < Width; ++X )
			{
				const float32 U = ( X + 0.5f ) / Width, V = ( Y + 0.5f ) / Height; // 全周の方角と仰角。
				const float32 Warm = 1.0f - NMath::Clamp( ( NMath::Max( NMath::Abs( U - 0.13f ) / 0.044f, NMath::Abs( V - 0.42f ) / 0.21f ) - 0.86f ) * 7.0f, 0.0f, 1.0f );
				const float32 Cool = 1.0f - NMath::Clamp( ( NMath::Max( NMath::Abs( U - 0.85f ) / 0.075f, NMath::Abs( V - 0.37f ) / 0.15f ) - 0.86f ) * 7.0f, 0.0f, 1.0f );
				const float32 Ceiling = NMath::Clamp( ( 0.19f - V ) * 3.5f, 0.0f, 0.60f ); // 上の反射を黒くしない広い光。
				const float32 Side = ( 1.0f - NMath::Clamp( ( NMath::Max( NMath::Abs( U - 0.70f ) / 0.028f, NMath::Abs( V - 0.43f ) / 0.21f ) - 0.84f ) * 6.0f, 0.0f, 1.0f ) ); // 板の向きにも細長い照明が映る。
				const float32 StudioSurround = 72.0f + 38.0f * ( 1.0f - V ); // スタジオの上側は明るく、床へ向けて環境光を緩やかに下げる。
				const auto Channel = [=]( float32 WarmColor, float32 CoolColor ) { return static_cast<uint8>( NMath::Min( 255.0f, StudioSurround + 85.0f * Ceiling + 0.74f * ( WarmColor * Warm + CoolColor * Cool ) + 128.0f * Side ) ); };
				Panorama.Set( X, Y, FColor32( Channel( 227.0f, 160.0f ), Channel( 207.0f, 203.0f ), Channel( 175.0f, 227.0f ) ) );
			}
		}
		return CMaterialEnvironmentMap::Create( Assets, "MaterialGlass.Studio", Panorama );
	}

	// 背景の色を、同じ材質インスタンスで変えながら不透明に描く。
	TSharedPtr<CMaterial> CreateBackdrop()
	{
		FMaterialDefinition Definition; // HDR背景に適用する表面材質。
		Definition.Domain = EMaterialDomain::Surface;
		Definition.Shading = EMaterialShading::Unlit;
		const int32 Color = Definition.Graph.AddNode( EMaterialNodeKind::VectorParameter, "BackdropColor", FVector4( 0.5f, 0.5f, 0.5f, 1.0f ) ); // 台や壁の色を個別に渡す。
		Definition.Graph.SetOutput( "Emissive", Color );
		return CMaterial::Create( Definition );
	}
}

bool CMaterialGlassScene::Initialize( const FString& Mode, bool bCloseUp, bool bFrostFocus, float32 YawDegrees, float32 FrostRoughness )
{
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>(); // このスタジオで使う画像を用意する窓口。
	CMaterialSubsystem* Materials = GetAppSubsystem<CMaterialSubsystem>(); // 共通の材質ライブラリ。
	if ( !Assets || !Materials || !NBackendInfo::IsDX12() )
	{
		return false;
	}
	const bool bBackground = Mode == "background"; // 透明物なしで、屈折前の色を検査する。
	const bool bNeutral = Mode == "neutral"; // IORが1・吸収なしなら背景をそのまま伝える。
	const bool bPolished = Mode == "polished"; // すりガラスのぼけを比較する対照。
	const bool bNoTint = Mode == "no-tint"; // 色付きガラスの屈折だけを比較する対照。
	if ( !Mode.IsEmpty() && !bBackground && !bNeutral && !bPolished && !bNoTint )
	{
		return false;
	}
	FRenderTargetDesc Description; // 色コピー元とコピー先でサイズ・形式・サンプル数をそろえる。
	Description.Width = RenderWidth;
	Description.Height = RenderHeight;
	Description.Format = ERenderTargetFormat::Float16;
	Description.bDepth = true;
	Scene = Assets->CreateRenderTarget( "MaterialGlass.Scene", Description );
	Description.bDepth = false;
	OpaqueCopy = Assets->CreateRenderTarget( "MaterialGlass.OpaqueCopy", Description );
	Depth = CMaterialSceneDepth::Create( *Assets, "MaterialGlass.Depth", RenderWidth, RenderHeight );
	Studio = CreateStudio( *Assets );
	Backdrop = CreateBackdrop();
	const auto Parent = Materials->LoadMaterial( "Engine:/Materials/Surface/Glass.gxmaterial" ); // 三種類のガラスが同じシェーダーを共有する。
	FMaterialHlslFeatures Features; // 描画を記録する前に、環境の映り込みがある版を作る。
	Features.bEnvironmentMap = true;
	const auto PrecompiledPath = Assets->ResolvePath( "Engine:/Shaders/Material/GlassStudio.ps5.gxshader" ); // この見本の環境マップ付きの版を探す。
	if ( !Scene || !OpaqueCopy || !Depth || !Studio || !Backdrop || !Backdrop->PrepareShaders() || !Parent || !Parent->PrepareSurfaceShaderVariant( Features, PrecompiledPath.Get( FString() ) ) || !Display.Initialize( *Assets, RenderWidth, RenderHeight ) )
	{
		if ( Parent )
		{
			LOG( LogMaterialGlass, Error, "Glass initialization: %s", *Parent->GetLastError() );
		}
		return false;
	}

	constexpr float32 Radius = 0.88f; // 描画する球と、シェーダーが計算する出射面を同じ半径にする。
	const FVector4 Tints[] = { FVector4( 0.995f, 0.998f, 1.0f, 1.0f ), FVector4( 0.47f, 0.81f, 0.72f, 1.0f ), FVector4( 0.83f, 0.89f, 0.95f, 1.0f ) }; // 同じ光で、吸収の色を比べられる透過率。
	for ( int32 Index = 0; Index < 3; ++Index )
	{
		Glass[Index] = CMaterial::CreateInstance( Parent );
		if ( !Glass[Index] )
		{
			return false;
		}
		CMaterial& Material = *Glass[Index]; // 色と粗さは個体ごとに変える。
		const float32 Roughness = bNeutral ? 0.0f : Index == 2 && !bPolished ? FrostRoughness : 0.034f; // 右の球だけ背景と照明の輪郭が広がる。
		const bool bSet = Material.SetVector( "Transmittance", bNeutral || bNoTint ? FVector4( 1.0f ) : Tints[Index] ) && Material.SetScalar( "ReferenceDistance", Index == 0 ? 0.10f : 1.30f ) && Material.SetScalar( "SphereRadius", Index == 0 ? 0.0f : Radius ) && Material.SetScalar( "Thickness", 0.085f ) && Material.SetScalar( "Roughness", Roughness ) && Material.SetScalar( "MicroNormalStrength", bNeutral ? 0.0f : Index == 2 ? 0.006f : 0.0016f ) && Material.SetScalar( "IOR", bNeutral ? 1.0f : 1.52f );
		if ( !bSet )
		{
			return false;
		}
	}

	const FVector3 Target = bCloseUp ? FVector3( bFrostFocus ? 2.05f : 0.0f, 1.05f, 0.0f ) : FVector3( 0.0f, 1.20f, 0.35f ); // 撮影の中心。
	const float32 Yaw = NMath::ToRadians( YawDegrees ); // 注目点の周囲を水平方向に回す。
	const float32 Distance = bCloseUp ? 3.0f : 6.95f;
	const FVector3 EyeOffset( NMath::Sin( Yaw ) * Distance, bCloseUp ? 0.13f : 0.27f, -NMath::Cos( Yaw ) * Distance );
	FCamera Camera = FCamera::MakePerspective( Target + EyeOffset, Target );
	const float32 DisplayFov = bCloseUp ? 0.69f : 0.60f; // 余白を増やしても表示範囲の画素密度を維持する。
	Camera.FovY = 2.0f * NMath::Atan( NMath::Tan( DisplayFov * 0.5f ) * ( static_cast<float32>( RenderHeight ) / ViewHeight ) );
	Camera.Near = 0.1f;
	Camera.Far = 24.0f;
	FMaterialSceneState State; // 合成まで不透明シーンの入力と光を共有する。
	State.SetCamera( Camera, { RenderWidth, RenderHeight } );
	State.OpaqueDepth = Depth;
	State.OpaqueColor = OpaqueCopy;
	State.EnvironmentMap = Studio;
	State.EnvironmentIntensity = 2.1f;
	State.LightColor = FVector3( 0.20f, 0.22f, 0.26f );

	const auto& Cube = NShaderMeshes::GetCube(); // 壁・床・台は同一形状を共有する。
	const auto& Sphere = NShaderMeshes::GetDetailedSphere(); // 接写で輪郭の分割が見えにくい球。
	struct FStudioPiece
	{
		FMatrix4x4 World; // 色と深度の両方で使う位置と大きさ。
		FVector4 Color; // 光が当たっている背景の色。
	};
	TArray<FStudioPiece> Pieces; // 屈折前の色と深度に、同じ形を同じ順で描く。
	const auto Add = [&]( const FVector3& Position, const FVector3& Size, const FVector4& Color )
	{
		Pieces.Add( FStudioPiece{ FMatrix4x4::Scale( Size ) * FMatrix4x4::Translate( Position ), Color } );
	};
	Add( FVector3( 0, -0.34f, 1.0f ), FVector3( 14, 0.5f, 16 ), FVector4( 0.30f, 0.32f, 0.35f, 1.0f ) );
	Add( FVector3( 0, 1.7f, 2.16f ), FVector3( 14, 6, 0.2f ), FVector4( 0.23f, 0.26f, 0.31f, 1.0f ) );
	for ( int32 Index = 0; Index < 25; ++Index )
	{
		const float32 X = ( Index - 12 ) * 0.36f; // 細い縞で、曲がり方とぼけを見比べる。
		const bool bWarm = ( Index % 2 ) == 0; // 同程度の明るさの暖色と寒色を交互に置く。
		const FVector4 Tint = bWarm ? FVector4( 0.76f, 0.61f, 0.43f, 1.0f ) : FVector4( 0.32f, 0.43f, 0.54f, 1.0f );
		Add( FVector3( X, 1.7f, 2.05f ), FVector3( 0.27f, 6.0f, 0.02f ), Tint );
	}
	Add( FVector3( 0, 1.60f, 2.027f ), FVector3( 12, 0.13f, 0.02f ), FVector4( 0.88f, 0.88f, 0.84f, 1.0f ) );
	Add( FVector3( 0, 0.82f, 2.027f ), FVector3( 12, 0.07f, 0.02f ), FVector4( 0.13f, 0.15f, 0.20f, 1.0f ) );
	for ( int32 Index = 0; Index < 3; ++Index )
	{
		Add( FVector3( ( Index - 1 ) * 2.05f, 0.0f, 0.0f ), FVector3( 1.76f, 0.36f, 1.36f ), FVector4( 0.18f, 0.22f, 0.26f, 1.0f ) );
		Add( FVector3( ( Index - 1 ) * 2.05f, 0.15f, -0.005f ), FVector3( 1.83f, 0.075f, 1.42f ), FVector4( 0.46f, 0.48f, 0.51f, 1.0f ) );
	}
	FDrawContext Commands( Frame ); // 最初に全パスを記録し、毎フレーム同じ条件で再生する。
	if ( !Depth->Begin( Commands, State ) )
	{
		return false;
	}
	for ( const auto& Piece : Pieces )
	{
		if ( !Depth->DrawMesh( Commands, Cube.Vertices.GetData(), Cube.Vertices.Num(), Cube.Indices.GetData(), Cube.Indices.Num(), Piece.World ) )
		{
			return false;
		}
	}
	Depth->End( Commands );
	if ( !Commands.PushTarget( Scene ) )
	{
		return false;
	}
	Commands.Clear( FColor32( 24, 30, 38 ) );
	Commands.ClearDepth();
	Commands.Depth( FDepthState::Normal() );
	Commands.Culling( EDrawCulling::None );
	Commands.Blend( EDrawBlend::Opaque );
	for ( const auto& Piece : Pieces )
	{
		if ( !Backdrop->SetVector( "BackdropColor", Piece.Color ) || !Backdrop->BeginSurface( Commands, State ) || !Backdrop->DrawSurfaceMesh( Commands, Cube.Vertices.GetData(), Cube.Vertices.Num(), Cube.Indices.GetData(), Cube.Indices.Num(), Piece.World, FColor32::White ) )
		{
			return false;
		}
		Backdrop->EndSurface( Commands );
	}
	if ( !bBackground )
	{
		Commands.CopyScreen( 0, 0, RenderWidth, RenderHeight, OpaqueCopy );
		Commands.PushClip( EdgeMargin - 4, EdgeMargin - 4, EdgeMargin + ViewWidth + 4, EdgeMargin + ViewHeight + 4 ); // ガラスの描画は表示と輪郭補間に要る範囲まで。
		Commands.Depth( FDepthState::ReadOnly() );
		Commands.Blend( EDrawBlend::Alpha );
		Commands.Filter( EDrawFilter::Bilinear );
		Commands.TextureAddress( EDrawTextureAddress::Clamp );
		Commands.Culling( EDrawCulling::None ); // ガラスのシェーダーが形状の法線で入射側を選ぶ。
		const FMatrix4x4 Panel = FMatrix4x4::Scale( FVector3( 1.44f, 1.7f, 0.09f ) ) * FMatrix4x4::RotateY( -0.62f ) * FMatrix4x4::Translate( FVector3( -2.05f, 1.04f, 0.08f ) ); // 傾けた厚い板は、明るい縁と横のずれが見える。
		constexpr int32 FrontFaceVertex = 20; // 立方体の手前向き（-Z）の四頂点だけを板に使う。
		if ( !Glass[0]->BeginSurface( Commands, State ) || !Glass[0]->DrawSurfaceMesh( Commands, Cube.Vertices.GetData() + FrontFaceVertex, 4, Cube.Indices.GetData(), 6, Panel, FColor32::White ) )
		{
			return false;
		}
		Glass[0]->EndSurface( Commands );
		for ( int32 Index = 1; Index < 3; ++Index )
		{
			const FMatrix4x4 World = FMatrix4x4::Scale( Radius ) * FMatrix4x4::Translate( FVector3( ( Index - 1 ) * 2.05f, 1.08f, 0.0f ) ); // 台に載ったガラス球。
			if ( !Glass[Index]->BeginSurface( Commands, State ) || !Glass[Index]->DrawSurfaceMesh( Commands, Sphere.Vertices.GetData(), Sphere.Vertices.Num(), Sphere.Indices.GetData(), Sphere.Indices.Num(), World, FColor32::White ) )
			{
				return false;
			}
			Glass[Index]->EndSurface( Commands );
		}
		Commands.PopClip();
	}
	Commands.Depth( FDepthState::Disabled() );
	Commands.Culling( EDrawCulling::None );
	Commands.Blend( EDrawBlend::Opaque );
	Commands.PopTarget();
	FSceneBloom Bloom; // 大きく広がるにじみは、輪郭と粗さの差を見せるため抑える。
	Bloom.Intensity = 0.10f;
	if ( !Display.Record( Commands, Scene, MakeNeutralSceneExposure(), 0.0f, false, 1.0f, Bloom ) )
	{
		return false;
	}
	const auto& Result = Display.RecordAntialiasing( Commands, true ); // 画面へ貼る前に輪郭のエイリアスを抑える。
	Commands.ImagePart( 0.0f, 80.0f, EdgeMargin, EdgeMargin, ViewWidth, ViewHeight, Result );
	LOG( LogMaterialGlass, Log, "Substrate glass scene prepared: HDR copy, depth-aware refraction and colored transmission" );
	return true;
}

void CMaterialGlassScene::Draw( IDrawExecutor& Executor ) const
{
	Executor.Execute( { Frame.Words.GetData(), Frame.Words.Num() } );
}
