// SPDX-License-Identifier: MIT
#include "ModelSceneView.h"

#include "Timing/ModelSceneGpuTimings.h"
#include "Library/Core/Interfaces/Platform/IPlatform.h"
#include "Library/Core/Interfaces/Render/IGpuTimestampResources.h"
#include "Library/Core/Interfaces/Render/IStaticModelSource.h"
#include "Library/Core/Interfaces/Render/ITextureDrawSource.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Draw/DrawContext.h"

bool CModelSceneView::Record( TArrayView<const FDrawSpan> Spans, FDrawContext& Output, ESceneRenderPath Path, const FCamera& Camera, FColor32 Background, FString& OutError, CModelSceneGpuTimings* Timings, const ModelSceneForwardOpaquePass& ForwardOpaque, TArrayView<const FModelSceneSurfaceDraw> Surfaces, TArrayView<const FModelSceneMaterialBinding> MaterialBindings, const ModelSceneGraphSetup& SetupGraph, bool bDepthPrepass, FSceneViewContext* ViewContext )
{
	if ( !IsInGameThread() )
	{
		OutError = "A model scene view must be recorded on the game thread.";
		return false;
	}
	const IPlatform* Platform = GetAppSubsystem<IPlatform>(); // 描画する画面の寸法を取得する窓口。
	IStaticModelSource* Models = GetAppSubsystem<IStaticModelSource>(); // 元の命令のモデルを解決する窓口。
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>(); // 方式や画面サイズに合う描画先を用意する窓口。
	if ( !Platform || !Models || !Assets )
	{
		OutError = "The backend must provide model geometry, asset loading and a drawable window.";
		return false;
	}

	const FCameraViewport Viewport { Platform->GetScreenWidth(), Platform->GetScreenHeight() }; // このフレームの記録サイズ。
	if ( !Commands.CaptureSpans( Spans, {}, Camera, Viewport, *Models, GetAppSubsystem<ITextureDrawSource>(), &OutError, MaterialBindings ) )
	{
		return false;
	}
	const auto& Color = Renderer.GetColor(); // 現在の方式で使っている描画先。
	if ( !Color || PreparedPath != Path || Renderer.HasDepthPrepass() != bDepthPrepass || Color->GetDesc().Width != Viewport.Width || Color->GetDesc().Height != Viewport.Height )
	{
		const FString Name = FString::Printf( "ModelSceneView.%p.%llu", static_cast<void*>( this ), static_cast<unsigned long long>( Generation + 1 ) ); // 同時に存在するビューと旧版を分ける名前。
		if ( !Renderer.Initialize( *Assets, Name, Path, Viewport, &OutError, bDepthPrepass ) )
		{
			return false;
		}
		PreparedPath = Path;
		++Generation;
		if ( Timings )
		{
			Timings->Initialize( GetAppSubsystem<IGpuTimestampResources>() );
		}
	}

	if ( ( !Surfaces.IsEmpty() || !Commands.GetBoundSurfaces().IsEmpty() ) && !Renderer.PrepareSurfaceInputs( *Assets, Surfaces, &OutError, Commands.GetBoundSurfaces() ) )
	{
		return false;
	}
	return Renderer.Record( Output, Commands, Background, &OutError, Timings, true, ForwardOpaque, Surfaces, SetupGraph, ViewContext );
}
