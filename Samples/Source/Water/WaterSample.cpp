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
																   "A water material (EngineContent/Materials/Surface/Water.gxmaterial) on a flat lake and on a floating ball of water. The color and the transparency come from the depth of the water, measured against the opaque shapes behind it (a depth map drawn from the camera), so the shore is clear and bright with foam, and the deep part is dark; it works on any shape, not only on planes. The surface moves with traveling waves in the vertex shader (TravelingWaves on the material output WorldPositionOffset; the normal comes from the moved surface), and finer layered 3D noise adds ripples that fade out where they are smaller than a pixel. The ball of water is an instance with no vertex waves. Reflections use a Fresnel term and the sky environment map. 1 toggles the depth, 2 the water ball, 3 stops the time; drag to orbit, wheel to zoom",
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

	// 頂点の波を、色で見せるマテリアル（測定用。--water-debug-waves）: R = 0.5 + 法線の x / 2、G = 0.5 + 高さ / 4、B = 0.5 + 法線の z / 2。
	// 波は TravelingWaves（振幅 0.25・波長 12・折れ具合 0.8・向き 20 度・広がり 35 度・速さ 0.7。1 でない速さで、速さの掛け算も確かめる）。検査（RunDX12SampleImageTests.ps1）が、同じ式から解析的に求めた値と、画素で比べる
	TSharedPtr<CMaterial> MakeWaveDebugMaterial()
	{
		FMaterialDefinition Definition;
		Definition.Domain = EMaterialDomain::Surface;
		Definition.Shading = EMaterialShading::Unlit;
		FMaterialGraph& Graph = Definition.Graph;
		auto Constant = [&]( float32 Value )
		{
			return Graph.AddNode( EMaterialNodeKind::Constant, FString(), FVector4( Value, 0.0f, 0.0f, 0.0f ) );
		};
		auto Binary = [&]( EMaterialNodeKind Kind, int32 A, int32 B )
		{
			const int32 Node = Graph.AddNode( Kind );
			Graph.Connect( Node, 0, A );
			Graph.Connect( Node, 1, B );
			return Node;
		};
		auto Component = [&]( int32 Source, const char* Swizzle )
		{
			const int32 Node = Graph.AddNode( EMaterialNodeKind::Mask, Swizzle );
			Graph.Connect( Node, 0, Source );
			return Node;
		};
		// 波の数は、パラメーターで渡す（頂点シェーダーが、パラメーターの置き場 b6 を読むことも確かめる）
		const int32 Waves = Graph.AddNode( EMaterialNodeKind::TravelingWaves );
		const char* const Names[6] = { "Amplitude", "Wavelength", "Steepness", "Direction", "Spread", "Speed" }; // ピン 2〜7
		const float32 Settings[6] = { 0.25f, 12.0f, 0.8f, 20.0f, 35.0f, 0.7f };
		for ( int32 Index = 0; Index < 6; ++Index )
		{
			Graph.Connect( Waves, 2 + Index, Graph.AddNode( EMaterialNodeKind::ScalarParameter, Names[Index], FVector4( Settings[Index], 0.0f, 0.0f, 0.0f ) ) );
		}
		Graph.SetOutput( "WorldPositionOffset", Waves );
		const int32 Normal = Graph.AddNode( EMaterialNodeKind::WorldNormal );
		const int32 Position = Graph.AddNode( EMaterialNodeKind::WorldPosition );
		const int32 Red = Binary( EMaterialNodeKind::Add, Constant( 0.5f ), Binary( EMaterialNodeKind::Multiply, Component( Normal, "x" ), Constant( 0.5f ) ) );
		const int32 Green = Binary( EMaterialNodeKind::Add, Constant( 0.5f ), Binary( EMaterialNodeKind::Multiply, Component( Position, "y" ), Constant( 0.25f ) ) );
		const int32 Blue = Binary( EMaterialNodeKind::Add, Constant( 0.5f ), Binary( EMaterialNodeKind::Multiply, Component( Normal, "z" ), Constant( 0.5f ) ) );
		const int32 Color = Graph.AddNode( EMaterialNodeKind::Append );
		Graph.Connect( Color, 0, Red );
		Graph.Connect( Color, 1, Green );
		Graph.Connect( Color, 2, Blue );
		Graph.SetOutput( "Emissive", Color );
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
	// 湖は、格子の頂点の間隔を MeshSpacing に入れる（間隔の 4 倍より短い波を弱め、2 倍で消す。粗い格子で波が乱れない）。水の玉は、平面でないので、頂点の波を 0 にする
	State->WaterSurface = CMaterial::CreateInstance( State->Water );
	State->WaterSurface->SetScalar( "MeshSpacing", FWaterDemoState::LakeSpacing );
	State->WaterBall = CMaterial::CreateInstance( State->Water );
	State->WaterBall->SetScalar( "WaveHeight", 0.0f );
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
	if ( NCommandLine::HasFlag( "water-debug-thickness" ) || NCommandLine::HasFlag( "water-debug-waves" ) )
	{
		State->Debug = NCommandLine::HasFlag( "water-debug-waves" ) ? MakeWaveDebugMaterial() : MakeDebugMaterial();
		if ( !State->Debug || !State->Debug->IsValid() || !State->Debug->PrepareShaders() )
		{
			State.Reset();
			return;
		}
	}
	State->bFlatFloor = NCommandLine::HasFlag( "water-flat" );
	const bool bFlat = State->bFlatFloor;
	State->Terrain = NShaderMeshes::MakeGrid( 20.0f, 96, [bFlat]( float32 X, float32 Z )
	{
		return TerrainHeight( X, Z, bFlat );
	} );
	State->Lake = NShaderMeshes::MakeGrid( FWaterDemoState::LakeHalfSize, FWaterDemoState::LakeCells );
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
	Screen.Text( 16, 56, "Water: 1 = depth map on/off, 2 = water ball, 3 = time, P = parameter panel, drag = orbit, wheel = zoom, R = auto orbit.", FColor32::Gray );
}
