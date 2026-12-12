#include "DeferredSample.h"

#include "Library/Framework/Render/Types/RenderTargetTypes.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Interfaces/Render/ITextureDrawSource.h"
#include "Library/Framework/Asset/Model/Model.h"
#include "Library/Framework/Render/Mesh/ModelPoseSnapshot.h"
#include "Library/Platform/System/CommandLine.h"
#include "Library/Framework/Render/Draw/ImmediateDraw.h"
#include "Source/Catalog/SampleCatalog.h"
#include "Source/Deferred/DeferredRig.h"
#include "Source/Deferred/DeferredSources.h"
#include "Source/Deferred/DeferredView.h"

namespace
{
	// サンプル集への登録（一覧に出す名前・説明・順番）
	const TSampleRegistrar<CDeferredSample> Registrar( FSampleInfo { "Deferred", "Deferred: G-buffer and deferred lighting", "Deferred rendering. A night square with 64 moving point and spot lights, neon grooves, spheres, pillars and glass is drawn in two ways that give the same picture. Forward lights every object while it is drawn. Deferred writes color, normal, depth and emission into a G-buffer of four render targets with one draw, then a lighting pass rebuilds the world position from the depth and lights each pixel once. The lights are culled per screen tile and depth slice into a light list (Forward+ and Deferred+). Keys switch the view, path, light culling and exposure; drag to orbit, wheel to zoom. On DX12, --deferred-model=lod adds an imported pyramid with two levels of detail", 51 } );

	// 場面の色の描画先の名前
	constexpr const char* SceneColorName = "deferred-scene-color";
	constexpr const char* GBufferName = "deferred-gbuffer";
	constexpr const char* OcclusionName = "deferred-ambient-occlusion";

	// 指定されたピラミッドを一度だけ準備する。lod は画面高さの 22% を境に二つの形状を切り替える。
	bool PrepareModel( FDeferredDemoState& State, CAssetSubsystem& Assets, const FString& Mode )
	{
		if ( Mode != "lod" && Mode != "base" && Mode != "coarse" )
		{
			return false;
		}
		// base と coarse は同じ視点で各段を単独表示する参照用。
		const TSharedPtr<CModel> Source = Assets.LoadModel( Mode == "coarse" ? "StaticModel/PyramidLow.obj" : "StaticModel/Pyramid.obj" );
		if ( !Source.IsValid() )
		{
			return false;
		}
		if ( Mode == "lod" )
		{
			// 下位段も基準モデルと同じ位置・大きさで制作してある。
			const TSharedPtr<CModel> Coarse = Assets.LoadModel( "StaticModel/PyramidLow.obj" );
			if ( !Coarse.IsValid() || !Source->SetStaticModelLods( { { Coarse, 0.22f } } ) )
			{
				return false;
			}
		}
		// この個体の所有付き形状から、描画時に繰り返し使用する材質範囲を準備する。
		const TSharedPtr<CModelInstance> Instance = Source->CreateInstance();
		if ( !Instance.IsValid() )
		{
			return false;
		}
		const FModelPoseSnapshot Pose = FModelPoseSnapshot::Capture( *Instance ); // 準備中の各段を保持する。
		if ( !Pose.GetView() )
		{
			return false;
		}
		State.ModelMesh = FStaticModelPassMesh::Create( *Pose.GetView(), GetAppSubsystem<ITextureDrawSource>() );
		if ( !State.ModelMesh.IsValid() )
		{
			return false;
		}
		FString Message; // 標準シェーダーの準備に失敗した理由。
		if ( !State.ModelPass.Initialize( &Message ) )
		{
			State.ModelMesh = {};
			LOG( LogTemp, Warning, "Deferred static model pass: %s", *Message );
			return false;
		}
		return true;
	}

	const char* ToViewText( int32 Mode )
	{
		switch ( Mode )
		{
		case 1:
			return "Albedo";
		case 2:
			return "Normal";
		case 3:
			return "Position (from the depth)";
		case 4:
			return "Depth";
		case 5:
			return "Emission";
		case 6:
			return "Ambient occlusion";
		default:
			return "Final";
		}
	}
}

void CDeferredSample::OnEnter()
{
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
	if ( Assets == nullptr )
	{
		return;
	}
	State = MakeShared<FDeferredDemoState>();

	// モデルを指定したときだけ、広場に固定形状を追加する。
	const TOptional<FString> ModelMode = NCommandLine::GetValue( "deferred-model" );
	if ( ModelMode.IsSet() && !PrepareModel( *State, *Assets, ModelMode.GetValue() ) )
	{
		LOG( LogTemp, Warning, "Could not prepare Deferred static model '%s' (lod, base or coarse).", *ModelMode.GetValue() );
	}

	// 場面の色は 16 ビットの浮動小数点（1 を超える明るさを残す）。Forward が直接描くので、奥行きバッファを持つ
	FRenderTargetDesc SceneColorDesc;
	SceneColorDesc.Width = FDeferredDemoState::ViewWidth;
	SceneColorDesc.Height = FDeferredDemoState::ViewHeight;
	SceneColorDesc.bAlpha = false;
	SceneColorDesc.bDepth = true;
	SceneColorDesc.Format = ERenderTargetFormat::Float16;
	SceneColorDesc.Channels = 4;
	State->SceneColor = Assets->CreateRenderTarget( SceneColorName, SceneColorDesc );
	if ( !State->SceneColor.IsValid() || !State->GBuffer.Create( *Assets, GBufferName, FDeferredDemoState::ViewWidth, FDeferredDemoState::ViewHeight ) || !NDeferredSources::CompileAll( *State, *Assets ) )
	{
		return;
	}

	// 環境遮蔽（計算シェーダー）。作れない実装・環境では、理由がログに出て、遮蔽なしのまま動く
	State->Occlusion.Create( *Assets, OcclusionName, FDeferredDemoState::ViewWidth, FDeferredDemoState::ViewHeight );

	SpawnObject<CDeferredRig>( State );
	SpawnObject<CDeferredView>( State )->SetDrawOrder( 0 );
}

void CDeferredSample::OnSampleDraw( FImmediateDraw& Screen )
{
	if ( !State.IsValid() )
	{
		return;
	}
	Screen.Text( 16, 56, *FString::Printf( "Deferred: %s path, view = %s (1 view, 2 path, 3 time, 4 light culling, 5 ambient occlusion %s, Q / E exposure, drag = orbit, wheel = zoom, R = auto orbit)", State->bDeferred ? "deferred" : "forward", ToViewText( State->ViewMode ), !State->Occlusion.IsValid() ? "unavailable" : State->bAmbientOcclusion ? "on" : "off" ), FColor32::Gray );
	// ライトカリングの統計: クラスタ（画面のタイル x 奥行きの層）ごとの光の一覧の長さの平均（使わないときは、全部の光）と、溢れたクラスタ（溢れたら、全部の光を評価する）
	const int32 NumTiles = State->TileGrid.GetNumClusters();
	// 検査用に統計をログへ出すとき（--deferred-tile-stats）は、画面の文字は描かない（絵の比べに、文字の違いを混ぜない）
	if ( NumTiles > 0 && !State->bLogTileStats )
	{
		const float64 Average = State->bTiles ? static_cast<float64>( State->TileGrid.GetTotalEntries() ) / static_cast<float64>( NumTiles ) : static_cast<float64>( FDeferredDemoState::NumLights );
		Screen.Text( 16, 88, *FString::Printf( "%d lights (%d spot), %d x %d tiles of %d px x %d depth slices, light culling %s (%s): %.1f lights per cluster, %d overflowed clusters (capacity %d)", FDeferredDemoState::NumLights, FDeferredDemoState::NumSpotLights, State->TileGrid.GetNumTilesX(), State->TileGrid.GetNumTilesY(), FDeferredDemoState::TileSize, State->TileGrid.GetNumSlices(), State->bTiles ? "on" : "off", State->bGpuLights ? "built on the GPU" : "built on the CPU", Average, State->TileGrid.GetNumOverflowedTiles(), State->TileCapacity ), FColor32( 200, 210, 230 ) );
	}
}
