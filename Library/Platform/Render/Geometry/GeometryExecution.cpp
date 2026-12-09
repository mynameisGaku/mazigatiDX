// SPDX-License-Identifier: MIT
#include "GeometryExecution.h"
#include "Library/Platform/System/CommandLine.h"

FGeometryExecution::FGeometryExecution( IRenderGeometry3D* InGeometry, ITextureDrawSource* InTextures, IGeometryBufferSource* InBuffers, IStaticModelSource* InModels )
	: Textures( InTextures )
	, Models( InModels )
	, Buffers( InBuffers )
	, Geometry( InGeometry )
{
	static const bool bDisabledByCommandLine = NCommandLine::HasFlag( "no-view-culling" ); // 比べるための切り替え（--no-view-culling で、視野の外の図形も描く）。Span ごとに引数を調べ直さない。
	bViewCulling = !bDisabledByCommandLine;
	static const bool bOcclusionDisabledByCommandLine = NCommandLine::HasFlag( "no-occlusion-culling" ); // 比べるための切り替え（--no-occlusion-culling で、隠れた図形も描く）。
	bOcclusionCulling = !bOcclusionDisabledByCommandLine;
}
