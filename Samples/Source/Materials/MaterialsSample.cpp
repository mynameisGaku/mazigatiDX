#include "MaterialsSample.h"

#include "Library/Core/Interfaces/Render/IRenderLookSettings.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Render/RenderLook.h"
#include "Library/Framework/Engine/BackendInfo.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Material/MaterialSubsystem.h"
#include "Library/Framework/Render/Draw/ImmediateDraw.h"
#include "Library/Framework/Render/Types/RenderTargetTypes.h"
#include "Source/Catalog/SampleCatalog.h"
#include "Source/Materials/MaterialsRig.h"
#include "Source/Materials/MaterialsView.h"
#include "Source/Materials/MaterialSnapshotScene.h"
#include "Source/Materials/MaterialGlassScene.h"
#include "Library/Platform/System/CommandLine.h"

DEFINE_LOG_CATEGORY_STATIC( LogMaterialsSample, Log )

namespace
{
	// サンプル集への登録（一覧に出す名前・説明・順番）
	const TSampleRegistrar<CMaterialsSample> Registrar( FSampleInfo { "Materials", "Materials: node graphs, post process, UI",
																	   "Materials made from node graphs (EngineContent/Materials): marble, car paint, rim glow, a checker and six Substrate materials on 3D shapes, lit by a sun with shadows, a point light and a sky environment map; a chain of post-process materials (grayscale, vignette, pixelate) on the scene, and UI materials (a glowing button that reacts to the mouse, a shimmering band). Number keys toggle the post-process passes; drag to orbit, wheel to zoom",
																	   51 } );

	// 文字の大きさ
	constexpr int32 LabelFontSize = 16;

	// 影のマップの大きさ（画素）
	constexpr int32 ShadowMapSize = 2048;

	// 撮影時の値を読み、範囲外は端に収める。有限でなければ既定に戻す。
	float32 ReadDisplaySetting( const char* Name, float32 Default, float32 Minimum, float32 Maximum )
	{
		const TOptional<FString> Option = NCommandLine::GetValue( Name );
		const float32 Value = Option.IsSet() ? static_cast<float32>( Option.GetValue().ToFloat( Default ) ) : Default;
		return NMath::IsFinite( Value ) ? NMath::Clamp( Value, Minimum, Maximum ) : Default;
	}

	// 組み込みのマテリアルを読む。無い・作れないときは null。
	// 環境マップと影を読む版のシェーダーも、ここ（メインスレッド）で作っておく（描く命令は、ほかのスレッドで記録されることがある）
	TSharedPtr<CMaterial> Load( CMaterialSubsystem& Materials, const char* Name )
	{
		const TSharedPtr<CMaterial> Material = Materials.LoadMaterial( FString::Printf( "Engine:/Materials/%s.gxmaterial", Name ) );
		FMaterialHlslFeatures Features;
		Features.bEnvironmentMap = true;
		Features.bShadowMap = true;
		if ( Material.IsValid() && Material->IsValid() && Material->PrepareShaders( Features ) )
		{
			return Material;
		}
		return TSharedPtr<CMaterial>();
	}
}

void CMaterialsSample::OnEnter()
{
	const TOptional<FString> GlassMode = NCommandLine::GetValue( "material-glass" ); // 背景や磨いた状態との比較を指定できる。
	bGlassRequested = GlassMode.IsSet() || NCommandLine::HasFlag( "material-glass" );
	if ( bGlassRequested )
	{
		GlassScene = MakeShared<CMaterialGlassScene>();
		const auto CloseUp = NCommandLine::GetValue( "glass-close-up" ); // 値が frost のときはすりガラス球に寄る。
		const bool bCloseUp = CloseUp.IsSet() || NCommandLine::HasFlag( "glass-close-up" );
		const bool bFrostFocus = CloseUp.IsSet() && CloseUp.GetValue() == "frost";
		const float32 YawDegrees = ReadDisplaySetting( "glass-yaw", 0.0f, -40.0f, 40.0f ); // 同じ対象の斜めからの見え方を撮影する。
		const float32 FrostRoughness = ReadDisplaySetting( "glass-roughness", 0.46f, 0.0f, 1.0f ); // 右の球で粗さによる見え方の差を撮る。
		if ( !GlassScene->Initialize( GlassMode.IsSet() ? GlassMode.GetValue() : FString(), bCloseUp, bFrostFocus, YawDegrees, FrostRoughness ) )
		{
			LOG( LogMaterialsSample, Error, "Could not prepare the DX12 Substrate glass scene." );
			GlassScene.Reset();
		}
		return;
	}
	const TOptional<FString> SnapshotMode = NCommandLine::GetValue( "material-snapshot" ); // 材質の固定と並列記録の比較。
	if ( SnapshotMode.IsSet() )
	{
		SnapshotScene = MakeShared<CMaterialSnapshotScene>();
		if ( !SnapshotScene->Initialize( SnapshotMode.GetValue() ) )
		{
			SnapshotScene.Reset();
		}
		return;
	}
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
	CMaterialSubsystem* Materials = GetAppSubsystem<CMaterialSubsystem>();
	if ( Assets == nullptr || Materials == nullptr )
	{
		return;
	}
	State = MakeShared<FMaterialsDemoState>();

	// 場面を描く描画先（3D を描くので、専用の奥行きバッファを持つ）。ポストプロセスは、これを画像として読む
	FRenderTargetDesc Desc;
	Desc.Width = FMaterialsDemoState::ViewWidth;
	Desc.Height = FMaterialsDemoState::ViewHeight;
	Desc.bAlpha = false;
	Desc.bDepth = true;
	if ( NCommandLine::HasFlag( "materials-hdr" ) )
	{
		const TOptional<FString> LookOption = NCommandLine::GetValue( "dx12-look" );
		ERenderLook Look = ERenderLook::Compat;
		if ( NBackendInfo::IsDX12() && LookOption.IsSet() && NRenderLook::TryParse( *LookOption.GetValue(), Look ) && Look == ERenderLook::Standard )
		{
			State->HdrDisplay = MakeShared<CMaterialsHdrDisplay>();
			// スタート時の共通設定を取り込む。B キーはサンプル側のコピーだけを更新する。
			if ( const IRenderLookSettings* Settings = GetAppSubsystem<IRenderLookSettings>() )
			{
				State->HdrBloom = Settings->GetSceneBloom();
				State->HdrExposure = Settings->GetSceneExposure();
			}
			if ( State->HdrDisplay->Initialize( *Assets, Desc.Width, Desc.Height ) )
			{
				// シーンは表示前の光を半精度の浮動小数点で保つ。
				FRenderTargetDesc HdrDesc = Desc;
				HdrDesc.Format = ERenderTargetFormat::Float16;
				State->SceneTarget = Assets->CreateRenderTarget( "materials-hdr-scene", HdrDesc );
			}
			if ( !State->SceneTarget )
			{
				LOG( LogMaterialsSample, Warning, "HDR display setup failed" );
				State->HdrDisplay.Reset();
			}
		}
		else
		{
			LOG( LogMaterialsSample, Warning, "The Materials HDR view requires --backend=dx12 --dx12-look=standard" );
		}
	}
	if ( !State->SceneTarget )
	{
		State->SceneTarget = Assets->CreateRenderTarget( "materials-scene", Desc );
	}
	State->bHdrFxaa = NCommandLine::HasFlag( "materials-fxaa" );
	State->HdrExposure.Ev = ReadDisplaySetting( "materials-hdr-ev", 0.0f, -4.0f, 4.0f );
	if ( NCommandLine::HasFlag( "materials-hdr-auto-exposure" ) )
	{
		State->HdrExposure.Mode = ESceneExposureMode::Auto;
	}
	State->HdrSaturation = ReadDisplaySetting( "materials-hdr-saturation", 1.0f, 0.0f, 2.0f );

	State->Checker = Load( *Materials, "Surface/Checker" );
	State->Marble = Load( *Materials, "Surface/Marble" );
	State->CarPaint = Load( *Materials, "Surface/CarPaint" );
	State->RimGlow = Load( *Materials, "Surface/RimGlow" );
	const char* SubstrateNames[FMaterialsDemoState::NumSubstrateSpheres] = { "Surface/BrushedMetal", "Surface/Pearl", "Surface/Wax", "Surface/RustedMetal", "Surface/CandyPaint", "Surface/HammeredMetal" };
	bool bSubstrateLoaded = true;
	for ( int32 Index = 0; Index < FMaterialsDemoState::NumSubstrateSpheres; ++Index )
	{
		State->SubstrateSpheres[Index] = Load( *Materials, SubstrateNames[Index] );
		bSubstrateLoaded = bSubstrateLoaded && State->SubstrateSpheres[Index].IsValid();
	}
	State->GlowButton = Load( *Materials, "UI/GlowButton" );
	State->Shimmer = Load( *Materials, "UI/Shimmer" );
	const TSharedPtr<CMaterial> Grayscale = Load( *Materials, "PostProcess/Grayscale" );
	const TSharedPtr<CMaterial> Vignette = Load( *Materials, "PostProcess/Vignette" );
	const TSharedPtr<CMaterial> Pixelate = Load( *Materials, "PostProcess/Pixelate" );
	// 場面の光: 空の絵から作る環境マップと、太陽の影。無くても、場面は描ける（空と地面の色の映り込みになり、影は落ちない）
	State->Environment = CMaterialEnvironmentMap::Load( *Assets, "Engine:/Environments/Sky.png" );
	State->Shadow = CMaterialShadowMap::Create( *Assets, "materials-shadow", ShadowMapSize );
	if ( !bSubstrateLoaded || !State->SceneTarget.IsValid() || !State->Checker || !State->Marble || !State->CarPaint || !State->RimGlow || !State->GlowButton || !State->Shimmer || !Grayscale || !Vignette || !Pixelate )
	{
		State.Reset();
		return;
	}
	// 周りを暗くする効果だけ、最初から入れておく
	State->PostStack.Add( Grayscale );
	State->PostStack.Add( Vignette );
	State->PostStack.Add( Pixelate );
	State->PostStack.GetEntry( 0 ).bEnabled = false;
	State->PostStack.GetEntry( 2 ).bEnabled = false;

	const TSharedPtr<CFont> Font = Assets->GetDefaultFont( LabelFontSize );
	SpawnObject<CMaterialsRig>( State );
	SpawnObject<CMaterialsView>( State, Font )->SetDrawOrder( 0 );
}

void CMaterialsSample::OnSampleDraw( FImmediateDraw& Screen )
{
	if ( bGlassRequested )
	{
		Screen.Flush();
		if ( GlassScene )
		{
			if ( IDrawExecutor* Executor = GetDrawExecutor() )
			{
				GlassScene->Draw( *Executor );
			}
			Screen.Text( 16, 57, "Substrate glass  |  Clear pane   /   Tinted sphere   /   Frosted sphere", FColor32::White );
		}
		else
		{
			Screen.Text( 16, 57, "The Substrate glass sample requires DX12.", FColor32::White );
		}
		return;
	}
	if ( SnapshotScene )
	{
		Screen.Flush();
		if ( IDrawExecutor* Executor = GetDrawExecutor() )
		{
			SnapshotScene->Draw( *Executor );
		}
		return;
	}
	Screen.Text( 16, 56, "Materials: keys 1-3 toggle post-process passes, 4 = time, drag = orbit, wheel = zoom, R = auto orbit.", FColor32::Gray );
}
