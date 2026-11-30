// SPDX-License-Identifier: MIT
#include "DX12SceneDrawRoutes.h"

#include "Library/Platform/DX12/Render/Geometry/DX12GeometryRenderer.h"

int32 CDX12SceneDrawRoute::GetWidth() const
{
	return Geometry.GetWidth();
}

int32 CDX12SceneDrawRoute::GetHeight() const
{
	return Geometry.GetHeight();
}

ERenderTargetColorFormat CDX12SceneDrawRoute::GetColorFormat() const
{
	return Geometry.GetColorFormat();
}

bool CDX12SceneDrawRoute::EnterFor( const FGeometryDrawState &State )
{
	if ( State.Mask.IsActive() )
	{
		return Geometry.EndSceneSegment(); // 2D のマスクは、従来の描画先でだけ使える
	}
	return Geometry.BeginSceneSegment();
}

bool CDX12SceneDrawRoute::DrawGeometry( const FGeometryVertex *Vertices, int32 NumVertices, const FGeometryDrawState &State )
{
	return EnterFor( State ) && Geometry.DrawGeometry( Vertices, NumVertices, State );
}

bool CDX12SceneDrawRoute::DrawTexturedGeometry( const FGeometryVertex *Vertices, int32 NumVertices, const FGeometryDrawState &State, const FTextureDrawView &Texture )
{
	return EnterFor( State ) && Geometry.DrawTexturedGeometry( Vertices, NumVertices, State, Texture );
}

bool CDX12SceneDrawRoute::DrawBufferGeometry( const FGeometryBufferDraw &Draw, const FGeometryDrawState &State, const FTextureDrawView *Texture )
{
	return EnterFor( State ) && Geometry.DrawBufferGeometry( Draw, State, Texture );
}

bool CDX12SceneDrawRoute::DrawGraphicsPipeline( const FGraphicsPipelineDraw &Draw )
{
	return Geometry.DrawGraphicsPipeline( Draw ); // 描画器が、区間を閉じてから描く
}

bool CDX12SceneDrawRoute::DrawGraphicsPipelineTransient( const FGraphicsPipelineTransientDraw &Draw )
{
	return Geometry.DrawGraphicsPipelineTransient( Draw ); // 描画器が、区間を閉じてから描く
}

void CDX12SceneDrawRoute::ClearDepth()
{
	Geometry.ClearDepth(); // 深度は、区間をまたいで同じもの
}

int32 CDX12OverlayDrawRoute::GetWidth() const
{
	return Geometry.GetWidth();
}

int32 CDX12OverlayDrawRoute::GetHeight() const
{
	return Geometry.GetHeight();
}

ERenderTargetColorFormat CDX12OverlayDrawRoute::GetColorFormat() const
{
	return Geometry.GetColorFormat();
}

bool CDX12OverlayDrawRoute::DrawGeometry( const FGeometryVertex *Vertices, int32 NumVertices, const FGeometryDrawState &State )
{
	return Geometry.EndSceneSegment() && Geometry.DrawGeometry( Vertices, NumVertices, State );
}

bool CDX12OverlayDrawRoute::DrawTexturedGeometry( const FGeometryVertex *Vertices, int32 NumVertices, const FGeometryDrawState &State, const FTextureDrawView &Texture )
{
	return Geometry.EndSceneSegment() && Geometry.DrawTexturedGeometry( Vertices, NumVertices, State, Texture );
}

bool CDX12OverlayDrawRoute::DrawBufferGeometry( const FGeometryBufferDraw &Draw, const FGeometryDrawState &State, const FTextureDrawView *Texture )
{
	return Geometry.EndSceneSegment() && Geometry.DrawBufferGeometry( Draw, State, Texture );
}

bool CDX12OverlayDrawRoute::DrawGraphicsPipeline( const FGraphicsPipelineDraw &Draw )
{
	return Geometry.DrawGraphicsPipeline( Draw );
}

bool CDX12OverlayDrawRoute::DrawGraphicsPipelineTransient( const FGraphicsPipelineTransientDraw &Draw )
{
	return Geometry.DrawGraphicsPipelineTransient( Draw );
}

void CDX12OverlayDrawRoute::ClearDepth()
{
	Geometry.ClearDepth();
}
