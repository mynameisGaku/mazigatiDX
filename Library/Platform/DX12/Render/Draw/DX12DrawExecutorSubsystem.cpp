// SPDX-License-Identifier: MIT
#include "DX12DrawExecutorSubsystem.h"
#include "Library/Core/Render/RenderLook.h"
#include "Library/Platform/DX12/Render/Look/DX12RenderLook.h"
#include "Library/Platform/BackendSelection.h"
#include "Library/Platform/Render/Canvas/CanvasDrawExecutor.h"
#include "Library/Framework/Subsystem/SubsystemCollection.h"
#include "Library/Platform/System/CommandLine.h"

REGISTER_SUBSYSTEM( CDX12DrawExecutorSubsystem )

bool CDX12DrawExecutorSubsystem::ShouldCreateSubsystem( CEngine& ) const
{
	return NBackendSelection::GetRequested() == EPlatformBackend::DX12;
}

void CDX12DrawExecutorSubsystem::Initialize( FSubsystemCollection& Collection )
{
	Surface = Collection.InitializeDependency<IRenderSurface>();
	Textures = Collection.InitializeDependency<ITextureDrawSource>();
	Buffers = Collection.InitializeDependency<IGeometryBufferSource>();
	Models = Collection.InitializeDependency<IStaticModelSource>();
	Fonts = Collection.InitializeDependency<IFontDrawSource>();
	Targets = Collection.InitializeDependency<IRenderTargetDrawSource>();
	Shaders = Collection.InitializeDependency<IShaderDrawSource>();
	// 見た目の水準（--dx12-look=compat | standard。DX12 の本体と同じ読み方で、読めなければ compat）。compat は、DxLib に合わせる。
	const ERenderLook Look = NDX12RenderLook::GetRequested();
	bSolidShapeAlphaSquared = Look == ERenderLook::Compat;
	bWideLines = Look == ERenderLook::Compat;
	bOcclusionEnabled = NCommandLine::HasFlag( "occlusion-culling" ) && !NCommandLine::HasFlag( "no-occlusion-culling" );
}

void CDX12DrawExecutorSubsystem::Deinitialize()
{
	Surface = nullptr;
	Textures = nullptr;
	Buffers = nullptr;
	Models = nullptr;
	Fonts = nullptr;
	Targets = nullptr;
	Shaders = nullptr;
	Occlusion = CGeometryOcclusionBuffer(); // 所有する升目と作業領域を返す。
}

void CDX12DrawExecutorSubsystem::Execute( const FDrawSpan& Span )
{
	if ( Surface )
	{
		CCanvasDrawExecutor Executor( *Surface, Textures, Buffers, Models, Fonts, Targets, Shaders ); // 状態を呼び出し単位で分離する。
		Executor.SetSolidShapeAlphaSquared( bSolidShapeAlphaSquared );
		Executor.SetWideLines( bWideLines );
		Executor.SetOcclusionBuffer( bOcclusionEnabled ? &Occlusion : nullptr );
		Executor.Execute( Span );
	}
}

bool CDX12DrawExecutorSubsystem::BeginOffscreenCapture( const FOffscreenCaptureDesc& Desc )
{
	return Surface && Surface->BeginOffscreenCapture( Desc );
}

bool CDX12DrawExecutorSubsystem::EndOffscreenCapture( TArray<FColor32>& Out )
{
	return Surface && Surface->EndOffscreenCapture( Out );
}
