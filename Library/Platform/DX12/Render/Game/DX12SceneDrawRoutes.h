// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Render/IRenderGeometry3D.h"

class CDX12GeometryRenderer;

//=============================================================================
// CDX12SceneDrawRoute
//   3D の描画の通り道。基本の 3D（頂点・画像つき・バッファ）を描く前に、標準見た目の 3D の区間（Docs/R7_COLOR_SPACE.md）を始めて、
//   線形の光の HDR の画像へ描かせる。シェーダーの描画は、区間用の版（SceneLinearPipeline）があれば区間で描き、なければ区間を閉じてから描く。
//   2D のマスクつきの描画は、区間を閉じてから従来の描画先へ描く。
//   区間を使わないフレーム（互換見た目・描画先のパス）では、何もせずに渡すだけ
//=============================================================================
class CDX12SceneDrawRoute final : public IRenderGeometry3D
{
  public:
	explicit CDX12SceneDrawRoute( CDX12GeometryRenderer &InGeometry ) : Geometry( InGeometry ) {}
	int32 GetWidth() const override;
	int32 GetHeight() const override;
	ERenderTargetColorFormat GetColorFormat() const override;
	bool DrawGeometry( const FGeometryVertex *Vertices, int32 NumVertices, const FGeometryDrawState &State ) override;
	bool DrawTexturedGeometry( const FGeometryVertex *Vertices, int32 NumVertices, const FGeometryDrawState &State, const FTextureDrawView &Texture ) override;
	bool DrawBufferGeometry( const FGeometryBufferDraw &Draw, const FGeometryDrawState &State, const FTextureDrawView *Texture = nullptr ) override;
	bool DrawGraphicsPipeline( const FGraphicsPipelineDraw &Draw ) override;
	bool DrawGraphicsPipelineTransient( const FGraphicsPipelineTransientDraw &Draw ) override;
	void ClearDepth() override;

  private:
	// 描く前に、この状態に合わせて区間を開ける（マスクつきなら閉じる）。区間を始められなければ false
	bool EnterFor( const FGeometryDrawState &State );
	CDX12GeometryRenderer &Geometry;
};

//=============================================================================
// CDX12OverlayDrawRoute
//   2D の描画（キャンバス）の通り道。描く前に 3D の区間を閉じる（HDR の画像をトーンマップして書き戻す）ので、2D は、従来どおり sRGB の値の描画先へ重なる。
//   シェーダーの描画の区間用の版は、使わない
//=============================================================================
class CDX12OverlayDrawRoute final : public IRenderGeometry3D
{
  public:
	explicit CDX12OverlayDrawRoute( CDX12GeometryRenderer &InGeometry ) : Geometry( InGeometry ) {}
	int32 GetWidth() const override;
	int32 GetHeight() const override;
	ERenderTargetColorFormat GetColorFormat() const override;
	bool DrawGeometry( const FGeometryVertex *Vertices, int32 NumVertices, const FGeometryDrawState &State ) override;
	bool DrawTexturedGeometry( const FGeometryVertex *Vertices, int32 NumVertices, const FGeometryDrawState &State, const FTextureDrawView &Texture ) override;
	bool DrawBufferGeometry( const FGeometryBufferDraw &Draw, const FGeometryDrawState &State, const FTextureDrawView *Texture = nullptr ) override;
	bool DrawGraphicsPipeline( const FGraphicsPipelineDraw &Draw ) override;
	bool DrawGraphicsPipelineTransient( const FGraphicsPipelineTransientDraw &Draw ) override;
	void ClearDepth() override;

  private:
	CDX12GeometryRenderer &Geometry;
};
