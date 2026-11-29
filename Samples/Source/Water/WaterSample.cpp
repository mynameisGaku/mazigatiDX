#include "WaterSample.h"

#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Material/MaterialSubsystem.h"
#include "Library/Framework/Render/Draw/ImmediateDraw.h"
#include "Library/Framework/Render/Types/RenderTargetTypes.h"
#include "Library/Platform/System/CommandLine.h"
#include "Source/Catalog/SampleCatalog.h"
#include "Source/Water/WaterView.h"

namespace
{
	// サンプル集への登録（一覧に出す名前・説明・順番）
	const TSampleRegistrar<CWaterSample> Registrar( FSampleInfo { "Water", "Water: depth-based color, waves and reflection on any shape",
																   "A water material (EngineContent/Materials/Surface/Water.gxmaterial) on a flat lake and on a floating ball of water. The color and the transparency come from the depth of the water, measured against the opaque shapes behind it (a depth map drawn from the camera), so the shore is clear and bright with foam, and the deep part is dark; it works on any shape, not only on planes. The waves are 3D noise in world space, fading out where they are smaller than a pixel. Reflections use a Fresnel term and the sky environment map. 1 toggles the depth, 2 the water ball, 3 stops the time; drag to orbit, wheel to zoom",
																   52 } );

	// 湖の底と岸の高さ（ワールドの y。水面は 0）。すり鉢の形に、浅瀬の砂州を足す。--water-flat のときは、平らな底（y = -2。測定用）
	float32 TerrainHeight( float32 X, float32 Z, bool bFlat )
	{
		if ( bFlat )
		{
			return -2.0f;
		}
		const float32 R2 = X * X + Z * Z;
		const float32 Bowl = -2.8f + 3.2f * ( R2 / 169.0f );
		const float32 Bar = 2.6f * NMath::Exp( -( ( X - 3.0f ) * ( X - 3.0f ) + ( Z - 2.0f ) * ( Z - 2.0f ) ) / 5.0f );
		return Bowl + Bar;
	}

	// 高さの場から、区画ごとの頂点とインデックスを作る（法線は、高さの差から。1 回の描画に収まる大きさ（頂点 169 個）の区画に分ける。区画のつなぎ目は、同じ式なので、段差が出ない）
	void BuildTerrain( TArray<NShaderMeshes::FMesh>& Patches, bool bFlat )
	{
		constexpr int32 Cells = 96;
		constexpr int32 PatchCells = 12;
		constexpr float32 HalfSize = 20.0f;
		constexpr float32 Step = HalfSize * 2.0f / static_cast<float32>( Cells );
		for ( int32 PatchRow = 0; PatchRow < Cells / PatchCells; ++PatchRow )
		{
			for ( int32 PatchColumn = 0; PatchColumn < Cells / PatchCells; ++PatchColumn )
			{
				NShaderMeshes::FMesh Mesh;
				for ( int32 Row = 0; Row <= PatchCells; ++Row )
				{
					for ( int32 Column = 0; Column <= PatchCells; ++Column )
					{
						const int32 GlobalColumn = PatchColumn * PatchCells + Column;
						const int32 GlobalRow = PatchRow * PatchCells + Row;
						const float32 X = -HalfSize + Step * static_cast<float32>( GlobalColumn );
						const float32 Z = -HalfSize + Step * static_cast<float32>( GlobalRow );
						const float32 DX = TerrainHeight( X + 0.05f, Z, bFlat ) - TerrainHeight( X - 0.05f, Z, bFlat );
						const float32 DZ = TerrainHeight( X, Z + 0.05f, bFlat ) - TerrainHeight( X, Z - 0.05f, bFlat );
						const FVector3 Normal = FVector3( -DX / 0.1f, 1.0f, -DZ / 0.1f ).Normalized();
						Mesh.Vertices.Add( FShaderVertex3D::Make( FVector3( X, TerrainHeight( X, Z, bFlat ), Z ), Normal, FColor32( 255, 255, 255, 255 ), static_cast<float32>( GlobalColumn ) / static_cast<float32>( Cells ), static_cast<float32>( GlobalRow ) / static_cast<float32>( Cells ) ) );
					}
				}
				const int32 Stride = PatchCells + 1;
				for ( int32 Row = 0; Row < PatchCells; ++Row )
				{
					for ( int32 Column = 0; Column < PatchCells; ++Column )
					{
						const uint16 TopLeft = static_cast<uint16>( Row * Stride + Column );
						const uint16 TopRight = static_cast<uint16>( TopLeft + 1 );
						const uint16 BottomLeft = static_cast<uint16>( TopLeft + Stride );
						const uint16 BottomRight = static_cast<uint16>( BottomLeft + 1 );
						Mesh.Indices.Add( TopLeft );
						Mesh.Indices.Add( BottomLeft );
						Mesh.Indices.Add( TopRight );
						Mesh.Indices.Add( TopRight );
						Mesh.Indices.Add( BottomLeft );
						Mesh.Indices.Add( BottomRight );
					}
				}
				Patches.Add( MoveTemp( Mesh ) );
			}
		}
	}

	// 後ろの不透明な物までの長さを、灰色（長さ / 10）で見せるマテリアル（測定用。--water-debug-thickness）
	TSharedPtr<CMaterial> MakeDebugMaterial()
	{
		FMaterialDefinition Definition;
		Definition.Domain = EMaterialDomain::Surface;
		Definition.Shading = EMaterialShading::Unlit;
		FMaterialGraph& Graph = Definition.Graph;
		const int32 Thickness = Graph.AddNode( EMaterialNodeKind::OpaqueThickness );
		const int32 Ten = Graph.AddNode( EMaterialNodeKind::Constant, FString(), FVector4( 10.0f, 0.0f, 0.0f, 0.0f ) );
		const int32 Divide = Graph.AddNode( EMaterialNodeKind::Divide );
		Graph.Connect( Divide, 0, Thickness );
		Graph.Connect( Divide, 1, Ten );
		const int32 Clamp = Graph.AddNode( EMaterialNodeKind::Saturate );
		Graph.Connect( Clamp, 0, Divide );
		const int32 White = Graph.AddNode( EMaterialNodeKind::Constant, FString(), FVector4( 1.0f, 1.0f, 1.0f, 0.0f ) );
		Graph.FindNode( White )->ValueComponents = 3;
		const int32 Grey = Graph.AddNode( EMaterialNodeKind::Multiply );
		Graph.Connect( Grey, 0, White );
		Graph.Connect( Grey, 1, Clamp );
		Graph.SetOutput( "Emissive", Grey );
		return CMaterial::Create( Definition );
	}
}

void CWaterSample::OnEnter()
{
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
	CMaterialSubsystem* Materials = GetAppSubsystem<CMaterialSubsystem>();
	if ( Assets == nullptr || Materials == nullptr )
	{
		return;
	}
	State = MakeShared<FWaterDemoState>();

	// 場面を描く描画先（3D を描くので、専用の奥行きバッファを持つ）
	FRenderTargetDesc Desc;
	Desc.Width = FWaterDemoState::ViewWidth;
	Desc.Height = FWaterDemoState::ViewHeight;
	Desc.bAlpha = false;
	Desc.bDepth = true;
	State->SceneTarget = Assets->CreateRenderTarget( "water-scene", Desc );

	// 水と砂と岩（砂と岩は、市松模様のマテリアルの、色だけ変えたインスタンス）。環境マップと影を読む版のシェーダーも、ここ（メインスレッド）で作っておく
	FMaterialHlslFeatures Features;
	Features.bEnvironmentMap = true;
	const TSharedPtr<CMaterial> Checker = Materials->LoadMaterial( "Engine:/Materials/Surface/Checker.gxmaterial" );
	State->Water = Materials->LoadMaterial( "Engine:/Materials/Surface/Water.gxmaterial" );
	if ( !Checker || !Checker->IsValid() || !Checker->PrepareShaders( Features ) || !State->Water || !State->Water->IsValid() || !State->Water->PrepareShaders( Features ) )
	{
		State.Reset();
		return;
	}
	State->Sand = CMaterial::CreateInstance( Checker );
	State->Sand->SetVector( "ColorA", FVector4( 0.86f, 0.78f, 0.58f, 1.0f ) );
	State->Sand->SetVector( "ColorB", FVector4( 0.76f, 0.67f, 0.48f, 1.0f ) );
	State->Sand->SetScalar( "Count", 48.0f );
	State->Rock = CMaterial::CreateInstance( Checker );
	State->Rock->SetVector( "ColorA", FVector4( 0.52f, 0.50f, 0.48f, 1.0f ) );
	State->Rock->SetVector( "ColorB", FVector4( 0.40f, 0.39f, 0.38f, 1.0f ) );
	State->Rock->SetScalar( "Count", 4.0f );
	State->Environment = CMaterialEnvironmentMap::Load( *Assets, "Engine:/Environments/Sky.png" );
	State->SceneDepth = CMaterialSceneDepth::Create( *Assets, "water-depth", FWaterDemoState::ViewWidth, FWaterDemoState::ViewHeight );
	if ( NCommandLine::HasFlag( "water-debug-thickness" ) )
	{
		State->Debug = MakeDebugMaterial();
		if ( !State->Debug || !State->Debug->IsValid() || !State->Debug->PrepareShaders() )
		{
			State.Reset();
			return;
		}
	}
	State->bFlatFloor = NCommandLine::HasFlag( "water-flat" );
	BuildTerrain( State->Terrain, State->bFlatFloor );
	if ( !State->SceneTarget.IsValid() || !State->SceneDepth.IsValid() )
	{
		State.Reset();
		return;
	}

	const TSharedPtr<CFont> Font = Assets->GetDefaultFont( 16 );
	SpawnObject<CWaterView>( State, Font )->SetDrawOrder( 0 );
}

void CWaterSample::OnSampleDraw( FImmediateDraw& Screen )
{
	Screen.Text( 16, 56, "Water: 1 = depth map on/off, 2 = water ball, 3 = time, drag = orbit, wheel = zoom, R = auto orbit.", FColor32::Gray );
}
