// SPDX-License-Identifier: MIT
#include "Geometry3DGallery.h"
#include "Library/Platform/System/CommandLine.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Asset/AssetSubsystem.h"

void CGeometry3DGallery::OnSpawn()
{
	if ( CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>() )
	{
		FPixelImage Image( 32, 32, FColor32( 40, 90, 210 ) ); // 表示に必要な画素を起動時に固定する。
		for ( int32 Y = 0; Y < 32; ++Y )
		{
			for ( int32 X = 0; X < 32; ++X )
			{
				if ( ( X / 4 + Y / 4 ) % 2 == 0 )
				{
					Image.Set( X, Y, FColor32( 250, 220, 100 ) );
				}
			}
		}
		Texture = Assets->CreateDynamicTexture( "Geometry3D.Checker", Image );
	}
	FMeshVertex Points[4]; // 右側に置く四角形。
	FVertex3D BufferPoints[4]; // 汎用バッファにも同じ形を渡す。
	for ( int32 Index = 0; Index < 4; ++Index )
	{
		Points[Index].Position[0] = Index & 2 ? 4.0f : 2.0f;
		Points[Index].Position[1] = Index & 1 ? 1.0f : -1.0f;
		Points[Index].U = Index & 2 ? 1.0f : 0.0f;
		Points[Index].V = Index & 1 ? 0.0f : 1.0f;
		BufferPoints[Index] = FVertex3D::Make( FVector3( Points[Index].Position[0], Points[Index].Position[1], 0 ), FVector3( 0, 0, -1 ), FColor32( 255, 255, 255 ), Points[Index].U, Points[Index].V );
	}
	const uint32 MeshIndices[6] = { 0, 1, 2, 2, 1, 3 }; // メッシュ用の32bitの面。
	const uint16 BufferIndices[6] = { 0, 1, 2, 2, 1, 3 }; // 汎用バッファ用の16bitの面。
	Mesh = CMeshBuffer::Create( TArrayView<const FMeshVertex>( Points, 4 ), TArrayView<const uint32>( MeshIndices, 6 ) );
	Vertices = CVertexBuffer::Create( TArrayView<const FVertex3D>( BufferPoints, 4 ) );
	Indices = CIndexBuffer::Create( TArrayView<const uint16>( BufferIndices, 6 ) );
}

void CGeometry3DGallery::Tick( float32 DeltaTime )
{
	static const TOptional<FString> FixedTime = NCommandLine::GetValue( "geometry-time" ); // 比較撮影用の固定時刻。
	if ( FixedTime.IsSet() )
	{
		Time = static_cast<float32>( FixedTime.GetValue().ToFloat( 0.0 ) );
		return;
	}
	Time += DeltaTime;
}

void CGeometry3DGallery::Draw( FDrawContext& Draw )
{
	const TOptional<FString> SceneOrder = NCommandLine::GetValue( "scene-order" ); // 透明描画の順序を検査する固定シーン。
	if ( SceneOrder.IsSet() && Texture.IsValid() )
	{
		const FString Mode = SceneOrder.GetValue(); // referenceは正しい記録順、unsortedは逆順の比較用。
		const bool bSort = Mode != "reference" && Mode != "unsorted"; // 明示した範囲だけを並べ替える。
		const bool bReverse = Mode == "reverse" || Mode == "unsorted"; // 記録順の違いを画像で比較する。
		Draw.PushCamera( FCamera::MakePerspective( FVector3( 0, 0, -9 ), FVector3( 0, 0, 0 ) ) );
		Draw.UseLighting( false );
		Draw.Depth( FDepthState::ReadOnly() );
		Draw.Blend( EDrawBlend::Alpha );
		if ( bSort )
		{
			Draw.BeginScene3D();
		}
		for ( int32 Step = 0; Step < 3; ++Step )
		{
			const int32 Index = bReverse ? 2 - Step : Step; // 不透明の奥、青の奥、赤の手前の順が基準。
			FDrawQuad3DData Quad; // 重なりが見える同じ大きさの板。
			Quad.Pos[2] = static_cast<float32>( 2 - Index );
			Quad.Width = 4;
			Quad.Height = 4;
			Quad.Handle = Texture->GetHandle();
			Quad.Color = Index == 0 ? FDrawRgba{ 40, 230, 60, 255 } : Index == 1 ? FDrawRgba{ 50, 70, 240, 128 } : FDrawRgba{ 240, 50, 60, 128 };
			if ( bSort )
			{
				Draw.SceneDrawKey3D( Index == 0 ? ESceneDrawClass::Opaque : ESceneDrawClass::Translucent, Quad.Pos[2] + 9 );
			}
			Draw.Quad3D( Quad );
		}
		if ( bSort )
		{
			Draw.EndScene3D();
		}
		Draw.PopCamera();
		return;
	}
	const FCamera Camera = FCamera::MakePerspective( FVector3( 5, 4, -9 ), FVector3( 0, 0, 0 ) ); // 箱全体を見るカメラ。
	if ( !Draw.PushCamera( Camera ) )
	{
		return;
	}
	Draw.UseLighting( false );

	const TOptional<FString> ForwardOption = NCommandLine::GetValue( "forward-case" ); // 組み合わせの比較撮影用。
	if ( ForwardOption.IsSet() )
	{
		const FString Case = ForwardOption.GetValue(); // CPUとGPUへ同じ描画命令を記録する。
		Draw.UseLighting( true );
		FLightingOptions Options;
		Options.bPixelLighting = Case == "pixel" || Case == "combined";
		Draw.LightingOptions( Options );
		const FColor32 DistanceColor( 70, 100, 160 ); // 距離フォグの比較色。
		const FColor32 HeightColor( 130, 90, 50 ); // 高さフォグの比較色。
		if ( Case == "distance-linear" || Case == "combined" )
		{
			Draw.Fog( FFogSettings::MakeLinear( DistanceColor, 4.0f, 20.0f ) );
		}
		if ( Case == "distance-exp" )
		{
			Draw.Fog( FFogSettings::MakeExponential( DistanceColor, 0.08f ) );
		}
		if ( Case == "distance-exp2" )
		{
			Draw.Fog( FFogSettings::MakeExponentialSquared( DistanceColor, 0.08f ) );
		}
		if ( Case == "height-linear" )
		{
			Draw.HeightFog( FFogSettings::MakeLinear( HeightColor, -1.0f, 3.0f ) );
		}
		if ( Case == "height-exp" || Case == "combined" )
		{
			Draw.HeightFog( FFogSettings::MakeExponential( HeightColor, 0.3f, 2.0f ) );
		}
		if ( Case == "height-exp2" )
		{
			Draw.HeightFog( FFogSettings::MakeExponentialSquared( HeightColor, 0.3f, 2.0f ) );
		}
	}
	Draw.WorldMatrix( FMatrix4x4::RotateY( Time * 0.5f ) );
	Draw.Cube3D( FVector3( -1, -1, -1 ), FVector3( 1, 1, 1 ), FColor32( 50, 160, 240 ) );
	Draw.Cube3D( FVector3( -1.03f, -1.03f, -1.03f ), FVector3( 1.03f, 1.03f, 1.03f ), FColor32( 255, 255, 255 ), FColor32( 0, 0, 0 ), false );
	Draw.WorldMatrix( FMatrix4x4() );
	Draw.Triangle3D( FVector3( -4, -1, 0 ), FVector3( -3, 1, 0 ), FVector3( -2, -1, 0 ), FColor32( 240, 80, 60 ) );
	// 奥の面を後から描いても、手前の三角形を覆わない。
	Draw.Triangle3D( FVector3( -4.3f, -1.3f, 1 ), FVector3( -3, 1.3f, 1 ), FVector3( -1.7f, -1.3f, 1 ), FColor32( 80, 190, 80 ) );
	Draw.TextureAddress( EDrawTextureAddress::Clamp, EDrawTextureAddress::Clamp );
	Draw.Filter( EDrawFilter::Nearest );
	if ( NCommandLine::HasFlag( "geometry-uv" ) )
	{
		FTextureTransform Uv; // 比較撮影用。中心付きの回転・非一様拡大・移動。
		Uv.Translation = FVector2( 0.125f, -0.25f );
		Uv.Scale = FVector2( 1.5f, 0.75f );
		Uv.RotationCenter = FVector2( 0.5f, 0.5f );
		Uv.Rotation = 0.3f;
		Draw.TextureTransform( Uv );
	}
	if ( Mesh.IsValid() && Texture.IsValid() )
	{
		Draw.Mesh3D( Mesh->GetVertexBuffer(), Mesh->GetIndexBuffer(), Mesh->GetNumVertices(), 0, Mesh->GetNumIndices(), Texture->GetHandle(), FMatrix4x4(), true );
	}
	Draw.Filter( EDrawFilter::Bilinear );
	Draw.WorldMatrix( FMatrix4x4::Translate( FVector3( 0, 2.5f, 0 ) ) );
	Draw.PrimitiveIndexedBuffer3D( Vertices, Indices, EDrawPrimitive::Triangles, Texture );
	Draw.ResetTextureTransform();
	Draw.WorldMatrix( FMatrix4x4() );
	Draw.Sphere3D( FVector3( -3, 0.2f, 3 ), 1.0f, 24, FColor32( 220, 140, 40 ) );
	Draw.Sphere3D( FVector3( -3, 0.2f, 3 ), 1.03f, 12, FColor32( 255, 255, 255 ), FColor32::Black, false );
	Draw.Capsule3D( FVector3( 0, -0.6f, 3 ), FVector3( 0.8f, 1.4f, 3 ), 0.4f, 20, FColor32( 70, 210, 140 ) );
	if ( Texture.IsValid() )
	{
		Draw.BillboardPivot3D( FVector3( -3, 2, 0 ), 1.4f, Texture, 0.5f, 1.0f, Time * 0.4f );
		FDrawQuad3DData Quad; // Y軸を保った、半透明の市松模様。
		Quad.Pos[0] = 3;
		Quad.Pos[1] = 2;
		Quad.Pos[2] = 3;
		Quad.Width = 1.6f;
		Quad.Height = 2;
		Quad.Orient = static_cast<int32>( EDrawQuadOrient::CameraY );
		Quad.Handle = Texture->GetHandle();
		Quad.Color.A = 160;
		Draw.Quad3D( Quad );
	}
	for ( int32 Index = -5; Index <= 5; ++Index )
	{
		const float32 Position = static_cast<float32>( Index ); // 地面の格子の位置。
		Draw.Line3D( FVector3( Position, -1.2f, -5 ), FVector3( Position, -1.2f, 5 ), FColor32( 80, 80, 80 ) );
		Draw.Line3D( FVector3( -5, -1.2f, Position ), FVector3( 5, -1.2f, Position ), FColor32( 80, 80, 80 ) );
	}
	Draw.PopCamera();
	Draw.Text( 20, 80, "Camera / depth / sphere / capsule / billboard / textured mesh and buffers", FColor32( 255, 255, 255 ) );
}
