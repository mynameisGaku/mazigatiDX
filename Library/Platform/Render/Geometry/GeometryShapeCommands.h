// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Platform/Render/Geometry/GeometryExecution.h"
#include "Library/Platform/Render/Geometry/GeometryOcclusionCulling.h"
#include "Library/Platform/Render/Geometry/GeometryShapeBatch.h"
#include "Library/Platform/Render/Geometry/GeometryVertexSubmitter.h"
#include "Library/Platform/Render/Geometry/GeometryViewCulling.h"

// 3Dの図形（点・線・円錐・三角形・立方体・球・カプセル・四角形・ビルボード・リボン・点列・GPUバッファの点列）の命令を、頂点にして、頂点の提出役へ渡す。
class CGeometryShapeCommands
{
public:
	CGeometryShapeCommands( FGeometryExecution& InRun, CGeometryVertexSubmitter& InSubmitter, CGeometryShapeBatch& InBatch );
	// 命令が、この役割のものなら実行する。ほかの命令なら NotHandled。
	EGeometryCommandResult Execute( const FDrawCommandView& View, FDrawRgb Bright, int32 Alpha, bool bAlphaBlend );
	// ShaderQuad3Dの四角形を、クリップ座標つきの頂点（三角形のリスト）にする。カメラ・ワールド行列・向きの決め方は、Quad3Dと同じ。失敗はfalse（Outを保つ）。
	bool BuildShaderQuad( const FDrawShaderQuad3DData& Data, TArray<FDrawShaderVertex3D>& Out );

private:
	// ローカルの箱が、視野の完全に外か、先に描いた面に完全に隠れるなら、省いた数を数えて true を返す（描かない）。
	bool IsCulledBox( const FVector3& Min, const FVector3& Max ) const;
	// 球・カプセル・円錐の、作り手の検査を通る値のときだけ、2 点 A・B と半径 Radius が作る範囲が、視野の完全に外か調べる（通らない値は、これまでどおり作り手が断る）。
	bool IsCulledRound( const float32 ( &A )[3], const float32 ( &B )[3], float32 Radius, int32 Div ) const;
	// 立体図形（立方体・球・カプセル・円錐）の頂点を描く。面を塗るものは、まとめる設定のとき、続く同じ状態の図形と 1 回にまとめる（描くのは、まとめたものを出すとき）。線のものは、すぐ描く。
	EGeometryCommandResult SubmitSolid( const TArray<FDrawVertex3D>& Vertices, bool bFill, FDrawRgb Bright, int32 ShapeAlpha, bool bAlphaBlend );

	FGeometryExecution& Run; // このSpanだけの3Dの状態と、借りた実行先。
	CGeometryViewCulling Culling; // 視野の外の図形を省く判定。
	CGeometryOcclusionCulling Occlusion; // 先に描いた面に隠れる図形を省く判定と、面を覚える役割。
	CGeometryVertexSubmitter& Submitter; // 連携する役割。
	CGeometryShapeBatch& Batch; // 面を塗る立体図形をまとめる役割。
	ITextureDrawSource*& Textures; // Run.Textures の別名。
	IGeometryBufferSource*& Buffers; // Run.Buffers の別名。
	IRenderGeometry3D*& Geometry; // Run.Geometry の別名。
	FMatrix4x4& World; // Run.World の別名。
	FCamera& Camera; // Run.Camera の別名。
	FGeometryDrawState& State; // Run.State の別名。
};
