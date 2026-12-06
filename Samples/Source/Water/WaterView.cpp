#include "WaterView.h"

#include "Library/Core/Interfaces/Input/IInput.h"
#include "Library/Core/Render/Photometry.h"
#include "Library/Framework/UI/Core/UIInputBridge.h"
#include "Library/Framework/UI/Widgets/UIScrollBox.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/State/RenderState3D.h"
#include "Library/Platform/System/CommandLine.h"

namespace
{
	// 空の色（晴れた昼）と、太陽（平行光）の照度と色合い、空の映り込みの強さ。
	// 太陽は、SI 単位（ルクス）の、様式化した値（Docs/R7_COLOR_SPACE.md の段階 C5）。基準の露出で、線形の光の値 0.95 になる明るさ
	const FColor32 SkyColor( 150, 182, 228, 255 );
	constexpr float32 SunLux = 117400.0f;
	const FVector3 SunTint( 1.0f, 0.9684f, 0.9053f );
	constexpr float32 SkyIntensity = 0.6f;

	// 注視点（湖の中心。水面のすこし下）
	const FVector3 OrbitTarget( 0.0f, -0.5f, 0.0f );
	constexpr float32 AutoOrbitSpeed = 0.06f;
	constexpr float32 MouseRadiansPerPixel = 0.008f;
	constexpr float32 MinDistance = 8.0f;
	constexpr float32 MaxDistance = 60.0f;
	constexpr float32 WheelZoomRate = 0.9f;
	constexpr float32 MinPitch = 0.08f;
	constexpr float32 MaxPitch = 1.45f;
	constexpr float32 FovY = 0.8f;
	constexpr float32 NearDistance = 0.05f; // 水面近くから見た波が近い面で切れにくい距離。
	constexpr float32 FarDistance = 200.0f;

	// 宙に浮かぶ水の玉（平面でない水）と、その中の石
	const FVector3 BallCenter( -5.5f, 3.4f, 5.5f );
	constexpr float32 BallRadius = 2.4f;
	const FVector3 StoneCenter( -5.5f, 2.6f, 5.5f );
	constexpr float32 StoneRadius = 0.8f;

	// 岩: 球と立方体（水の中に沈んでいるもの・水面から出ているもの）
	struct FRock
	{
		bool bCube;
		FVector3 Position;
		float32 Size;
	};
	const FRock Rocks[] = {
		{ false, FVector3( -4.0f, -1.2f, 3.0f ), 1.0f },
		{ true, FVector3( 6.0f, -1.4f, -4.0f ), 2.0f },
		{ false, FVector3( -7.0f, 0.0f, -6.0f ), 1.5f },
		{ false, FVector3( 0.5f, -1.8f, -7.0f ), 0.9f },
	};

	constexpr int32 LegendMargin = 16;
	constexpr int32 LegendLineHeight = 22;

	// 調整パネルの置き場（画面の右。上の 80 は見出し）
	constexpr float32 PanelWidth = 360.0f;
	constexpr float32 PanelTop = 90.0f;
	constexpr float32 PanelHeight = 620.0f;
	constexpr float32 PanelRight = 1270.0f;
}

void CWaterView::BuildPanel()
{
	bPanelBuilt = true;
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
	if ( Assets == nullptr || !State.IsValid() || !State->WaterSurface.IsValid() )
	{
		return;
	}
	FUIDefaultStyle::Load( *Assets, Style );
	const TSharedPtr<CFont> Body = Assets->GetDefaultFont( 16 );
	// パネル: 湖の水（インスタンス）のパラメーターのうち、範囲を持つものを、見出しごとに並べる。並べるものと範囲は、Water.gxmaterial が決める
	Panel = MakeShared<CUIMaterialParameterPanel>();
	const TArray<FString> GroupOrder = { "Vertex waves", "Ripples", "Color", "Shore", "Foam", "Surface" }; // 頂点の波を先頭に
	Panel->Build( State->WaterSurface, Style.Slider, Body, PanelWidth - 48.0f, GroupOrder );
	TSharedPtr<CUIScrollBox> Scroll = MakeShared<CUIScrollBox>();
	Scroll->AddChild( Panel );
	FUILayoutProperties ScrollLayout = Scroll->GetLayout();
	ScrollLayout.Offsets = FUIMargin( PanelRight - PanelWidth, PanelTop, PanelWidth, PanelHeight );
	ScrollLayout.Padding = FUIMargin( 14.0f, 12.0f );
	Scroll->SetLayout( ScrollLayout );
	Scroll->SetBackground( Style.Panel );
	PanelRoot = MakeShared<CUICanvasPanel>();
	PanelRoot->AddChild( Scroll );
	Screens.SetArea( FUIRect( 0.0f, 0.0f, 1280.0f, 720.0f ) );
	FUITooltipStyle TooltipStyle;
	TooltipStyle.Background = Style.Tooltip;
	TooltipStyle.Font = Body;
	Screens.SetTooltipStyle( TooltipStyle );
	FUIScreenOptions Options;
	Options.bModal = false;
	Options.bBlocksGameInput = false;
	Options.bPopOnCancel = false;
	Screens.Push( PanelRoot, Options );
}

CWaterView::CWaterView( const TSharedPtr<FWaterDemoState>& InState, const TSharedPtr<CFont>& InFont )
	: State( InState )
	, Font( InFont )
{
	UpdateCamera();
}

void CWaterView::UpdateCamera()
{
	if ( !State.IsValid() )
	{
		return;
	}
	const FVector3 Direction( NMath::Sin( Yaw ) * NMath::Cos( Pitch ), NMath::Sin( Pitch ), -NMath::Cos( Yaw ) * NMath::Cos( Pitch ) );
	FCamera Camera = FCamera::MakePerspective( OrbitTarget + Direction * Distance, OrbitTarget, FovY );
	Camera.Near = NearDistance;
	Camera.Far = FarDistance;
	State->Camera = Camera;
}

void CWaterView::Tick( float32 DeltaTime )
{
	if ( !State.IsValid() )
	{
		return;
	}
	static const TOptional<FString> FixedTime = NCommandLine::GetValue( "water-fixed-time" ); // 比べる撮影では、時間と視点を固定する。
	if ( FixedTime.IsSet() )
	{
		State->Time = static_cast<float32>( FixedTime.GetValue().ToFloat( 0.0 ) );
		bAutoOrbit = false;
	}
	else if ( State->bTimeRunning )
	{
		State->Time += DeltaTime;
	}
	// 撮影用: --water-view=<横の向き>,<俯角>,<距離>（ラジアン・ラジアン・長さ）で、視点を決める（水平に近い視点の再現など）。毎フレーム、この値にする
	static const TOptional<FString> FixedView = NCommandLine::GetValue( "water-view" );
	if ( FixedView.IsSet() )
	{
		const TArray<FString> Parts = FixedView.GetValue().ParseIntoArray( "," );
		if ( Parts.Num() == 3 )
		{
			Yaw = static_cast<float32>( Parts[0].ToFloat( 0.0 ) );
			Pitch = NMath::Clamp( static_cast<float32>( Parts[1].ToFloat( 0.0 ) ), MinPitch, MaxPitch );
			Distance = NMath::Clamp( static_cast<float32>( Parts[2].ToFloat( 0.0 ) ), MinDistance, MaxDistance );
			bAutoOrbit = false;
		}
	}
	const IInput* Input = GetAppSubsystem<IInput>();
	static const bool bShowPanel = NCommandLine::HasFlag( "water-show-panel" ); // 撮影用: 最初から調整パネルを出す
	if ( Input != nullptr && Input->IsKeyPressed( EKey::P ) )
	{
		bPanelVisible = !bPanelVisible;
	}
	if ( bShowPanel && !bPanelBuilt )
	{
		bPanelVisible = true;
	}
	if ( bPanelVisible && !bPanelBuilt )
	{
		BuildPanel();
	}
	// 調整パネルが、ポインターを使っている間（スライダーを動かしている・パネルの上にある）は、カメラを動かさない
	bool bUiUsesPointer = false;
	if ( bPanelVisible && !Screens.IsEmpty() )
	{
		FUIInputFrame Frame = NUIInput::MakeFrame( Input, Input, nullptr );
		Frame.DeltaTime = DeltaTime;
		bUiUsesPointer = Screens.Update( Frame ).ConsumesPointer();
	}
	bool bTouched = false;
	if ( Input != nullptr && !bUiUsesPointer )
	{
		const FMouseState& Mouse = Input->GetMouseState();
		if ( Input->IsMouseButtonDown( EMouseButton::Left ) && ( Mouse.DeltaX != 0 || Mouse.DeltaY != 0 ) )
		{
			Yaw += static_cast<float32>( Mouse.DeltaX ) * MouseRadiansPerPixel;
			Pitch = NMath::Clamp( Pitch + static_cast<float32>( Mouse.DeltaY ) * MouseRadiansPerPixel, MinPitch, MaxPitch );
			bTouched = true;
		}
		if ( Mouse.WheelY != 0.0f )
		{
			Distance = NMath::Clamp( Distance * NMath::Pow( WheelZoomRate, Mouse.WheelY ), MinDistance, MaxDistance );
			bTouched = true;
		}
		if ( Input->IsKeyPressed( EKey::R ) )
		{
			bAutoOrbit = true;
			bTouched = false;
		}
		if ( Input->IsKeyPressed( EKey::Num1 ) )
		{
			State->bDepthEnabled = !State->bDepthEnabled;
		}
		if ( Input->IsKeyPressed( EKey::Num2 ) )
		{
			State->bBallVisible = !State->bBallVisible;
		}
		if ( Input->IsKeyPressed( EKey::Num3 ) )
		{
			State->bTimeRunning = !State->bTimeRunning;
		}
	}
	if ( bTouched )
	{
		bAutoOrbit = false;
	}
	if ( bAutoOrbit )
	{
		Yaw += AutoOrbitSpeed * DeltaTime;
	}
	UpdateCamera();
}

template<typename TVisit>
void CWaterView::VisitOpaque( TVisit&& Visit ) const
{
	Visit( *State->Sand, State->Terrain, FMatrix4x4::Identity );
	if ( State->bFlatFloor )
	{
		return;
	}
	for ( const FRock& Rock : Rocks )
	{
		const FMatrix4x4 World = FMatrix4x4::Scale( Rock.Size ) * FMatrix4x4::Translate( Rock.Position );
		Visit( *State->Rock, Rock.bCube ? NShaderMeshes::GetCube() : NShaderMeshes::GetSphere(), World );
	}
	if ( State->bBallVisible )
	{
		Visit( *State->Rock, NShaderMeshes::GetSphere(), FMatrix4x4::Scale( StoneRadius ) * FMatrix4x4::Translate( StoneCenter ) );
	}
}

void CWaterView::RecordScene( FDrawContext& CommandList, const FMaterialSceneState& Scene ) const
{
	FDepthState DepthState;
	DepthState.bTestDepth = true;
	DepthState.bWriteDepth = true;
	CommandList.Depth( DepthState );
	CommandList.Culling( EDrawCulling::None );
	CommandList.Filter( EDrawFilter::Bilinear );
	CommandList.TextureAddress( EDrawTextureAddress::Wrap );
	CommandList.Blend( EDrawBlend::Opaque );
	VisitOpaque( [&]( CMaterial& Material, const NShaderMeshes::FMesh& Mesh, const FMatrix4x4& World )
	{
		if ( Material.BeginSurface( CommandList, Scene ) )
		{
			Material.DrawSurfaceMesh( CommandList, Mesh.Vertices.GetData(), Mesh.Vertices.Num(), Mesh.Indices.GetData(), Mesh.Indices.Num(), World, FColor32( 255, 255, 255, 255 ) );
			Material.EndSurface( CommandList );
		}
	} );

	// 水: アルファ合成。深度は、読むだけ（水どうしが、互いを隠さない）。測定用（--water-debug-thickness・--water-debug-waves）は、合成なしで、湖だけ
	FDepthState WaterDepth;
	WaterDepth.bTestDepth = true;
	WaterDepth.bWriteDepth = false;
	CommandList.Depth( WaterDepth );
	if ( !State->Debug )
	{
		CommandList.Blend( EDrawBlend::Alpha, 255 );
	}
	CMaterial& Lake = State->Debug ? *State->Debug : *State->WaterSurface;
	if ( !State->Debug )
	{
		// 波が重なる角度（水平に近い視点）では、湖の三角形が描く順に混ざり、奥の水が手前の水の上に出てギザギザになる。
		// 先に、色を変えずに（係数は Src = 0、Dest = 1）湖の奥行きだけを書き、いちばん手前の水面だけが合成されるようにする。
		FDepthState WaterDepthOnly;
		WaterDepthOnly.bTestDepth = true;
		WaterDepthOnly.bWriteDepth = true;
		CommandList.Depth( WaterDepthOnly );
		FCustomBlend KeepColor;
		KeepColor.SrcColor = EDrawBlendFactor::Zero;
		KeepColor.DestColor = EDrawBlendFactor::One;
		KeepColor.SrcAlpha = EDrawBlendFactor::Zero;
		KeepColor.DestAlpha = EDrawBlendFactor::One;
		CommandList.CustomBlend( KeepColor );
		if ( Lake.BeginSurface( CommandList, Scene ) )
		{
			Lake.DrawSurfaceMesh( CommandList, State->Lake.Vertices.GetData(), State->Lake.Vertices.Num(), State->Lake.Indices.GetData(), State->Lake.Indices.Num(), FMatrix4x4::Identity, FColor32( 255, 255, 255, 255 ) );
			Lake.EndSurface( CommandList );
		}
		CommandList.Depth( WaterDepth );
		CommandList.Blend( EDrawBlend::Alpha, 255 );
	}
	if ( Lake.BeginSurface( CommandList, Scene ) )
	{
		Lake.DrawSurfaceMesh( CommandList, State->Lake.Vertices.GetData(), State->Lake.Vertices.Num(), State->Lake.Indices.GetData(), State->Lake.Indices.Num(), FMatrix4x4::Identity, FColor32( 255, 255, 255, 255 ) );
		Lake.EndSurface( CommandList );
	}
	if ( State->bBallVisible && !State->Debug && State->WaterBall->BeginSurface( CommandList, Scene ) )
	{
		// 玉の裏側は、描かない（表側だけ。裏側まで描くと、水が二重に重なる）
		CommandList.Culling( EDrawCulling::BackFaces );
		const NShaderMeshes::FMesh& Ball = NShaderMeshes::GetSphere();
		State->WaterBall->DrawSurfaceMesh( CommandList, Ball.Vertices.GetData(), Ball.Vertices.Num(), Ball.Indices.GetData(), Ball.Indices.Num(), FMatrix4x4::Scale( BallRadius ) * FMatrix4x4::Translate( BallCenter ), FColor32( 255, 255, 255, 255 ) );
		State->WaterBall->EndSurface( CommandList );
	}
	CommandList.Blend( EDrawBlend::Opaque );
	CommandList.Culling( EDrawCulling::None );
}

void CWaterView::RecordLegend( FDrawContext& CommandList ) const
{
	if ( !Font.IsValid() )
	{
		return;
	}
	FTextStyle Shadow;
	Shadow.bShadow = true;
	Shadow.ShadowColor = FColor32( 0, 0, 0 );
	FString Lines[4];
	Lines[0] = FString::Printf( "1  Depth map (OpaqueThickness): %s", State->bDepthEnabled ? "on" : "off (every pixel is deep water)" );
	Lines[1] = FString::Printf( "2  Water ball (a water surface that is not a plane): %s", State->bBallVisible ? "on" : "off" );
	Lines[2] = FString::Printf( "3  Time: %s (%.1f s)", State->bTimeRunning ? "running" : "stopped", State->Time );
	Lines[3] = "Water.gxmaterial: vertex waves (TravelingWaves), Beer-Lambert depth color, layered noise ripples, Fresnel sky reflection, shore foam";
	for ( int32 Index = 0; Index < 4; ++Index )
	{
		const FColor32 Color = Index == 3 ? FColor32( 170, 176, 192 ) : FColor32( 226, 232, 246 );
		Font->RecordStyled( CommandList, static_cast<float32>( FWaterDemoState::ViewLeft + LegendMargin ), static_cast<float32>( FWaterDemoState::ViewTop + LegendMargin + Index * LegendLineHeight ), *Lines[Index], Color, Shadow );
	}
}

void CWaterView::Draw( FDrawContext& CommandList )
{
	if ( !State.IsValid() || !State->SceneTarget.IsValid() || !State->Camera.IsValid() )
	{
		return;
	}
	const FCamera& Camera = State->Camera;
	FMaterialSceneState Scene;
	Scene.SetCamera( Camera, State->GetSceneViewport() );
	Scene.Time = State->Time;
	Scene.LightColor = SunTint * NPhotometry::LuxToLinear( SunLux );
	Scene.EnvironmentMap = State->Environment;
	Scene.EnvironmentIntensity = SkyIntensity;

	// ① 不透明な形の深度を、カメラから見た深度の画像へ描く
	CommandList.Culling( EDrawCulling::None );
	if ( State->SceneDepth->Begin( CommandList, Scene ) )
	{
		VisitOpaque( [&]( CMaterial&, const NShaderMeshes::FMesh& Mesh, const FMatrix4x4& World )
		{
			State->SceneDepth->DrawMesh( CommandList, Mesh.Vertices.GetData(), Mesh.Vertices.Num(), Mesh.Indices.GetData(), Mesh.Indices.Num(), World );
		} );
		State->SceneDepth->End( CommandList );
	}
	Scene.OpaqueDepth = State->bDepthEnabled ? State->SceneDepth : TSharedPtr<CMaterialSceneDepth>();

	// ② 場面を、描画先へ描く
	if ( !CommandList.PushTarget( State->SceneTarget ) )
	{
		return;
	}
	CommandList.Clear( SkyColor );
	CommandList.ClearDepth();
	RecordScene( CommandList, Scene );
	CommandList.PopTarget();

	// ③ 描画先の絵を貼って、説明を書く
	FDepthState NoDepth;
	NoDepth.bTestDepth = false;
	NoDepth.bWriteDepth = false;
	CommandList.Depth( NoDepth );
	static const bool bShowDepthMap = NCommandLine::HasFlag( "water-show-depth-map" ); // 測定用: 深度の画像そのものを見せる（赤の濃さ = 深度 / Far）
	CommandList.Image( static_cast<float32>( FWaterDemoState::ViewLeft ), static_cast<float32>( FWaterDemoState::ViewTop ), bShowDepthMap ? State->SceneDepth->GetTarget() : State->SceneTarget );
	RecordLegend( CommandList );
	if ( bPanelVisible && !Screens.IsEmpty() )
	{
		Screens.Paint( CommandList );
	}
}
