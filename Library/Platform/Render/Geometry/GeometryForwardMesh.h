// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Platform/Render/Geometry/GeometryExecution.h"

// GPU が変換と光を計算する経路（共有のメッシュを GPU に置いて描く）。影・フォグ・画素ごとの光などは、この経路では描けない。
class CGeometryForwardMesh
{
public:
	explicit CGeometryForwardMesh( FGeometryExecution& InRun );
	// 光・材質・カメラの定数（b6 と同じ並び。FForwardMeshDraw::NumLightFloats 個）を、いまのライトの状態から作る。
	void FillLightConstants( float32* Constants, FDrawRgb Bright ) const;
	// GPU が変換と光を計算する経路を、いま使えるか（メッシュによらない条件）。
	bool CanDrawForward() const;
	// 共有のメッシュを GPU で描けるか。
	bool CanDrawForward( const FStaticModelDrawView& Model ) const;
	// 頂点と添字を材質範囲ごとにGPUへ渡す。bTransientなら登録を省き、Bright・bLitは呼出側の規約を使う。
	// 描けた範囲の数を返す。描けなかった範囲から先は呼び出し側が描く。
	int32 DrawMeshForward( const FStaticModelDrawView& Model, int32 ModelAlpha, bool bAlphaBlend, bool bInferAlpha = true, FDrawRgb Bright = FDrawRgb(), bool bLit = true, bool bTransient = false );


	// 同じ共有メッシュを 1 回にまとめるための条件を調べる。
	bool CanDrawRigidInstances( const FStaticModelDrawView& Model ) const;
	// 最初の個体から光・材質・深度などの共通値と、最初の行列を取り出す。
	void PrepareRigidInstanceDraw( const FStaticModelDrawView& Model, FForwardMeshDraw& Draw ) const;
	// 現在の配置を個体用の行列へ写す。共通の描画値には触れない。
	void PrepareInstance( FForwardMeshInstance& Instance ) const;
	// まとめられなかった個体を、既存の Forward の経路で描き直す。失敗時は false。
	bool DrawPreparedInstance( FForwardMeshDraw& Draw, const FForwardMeshInstance& Instance );
	// 記録済みの個別 Forward 描画数。CPU での代替処理と影用の描画を除く。
	int32 GetNumIndividualDraws() const { return NumIndividualDraws; }

private:
	// 描く個体の行列を指定された場所へ書く。個別描画とまとめ描画で同じ式を使う。
	void PrepareMatrices( float32 ( &ClipMatrix )[16], float32 ( &WorldMatrix )[16], float32 ( &Normals )[16] ) const;
	// 材質範囲によらない描画値を初期化する。
	void PrepareMeshDraw( FForwardMeshDraw& Draw, const FStaticModelDrawView& Model, int32 ModelAlpha, FDrawRgb Bright, bool bLit, bool bTransient ) const;
	// 影の絵を描いているとき、光から見た深度だけを GPU で書く。影を落とさない範囲（画像つき・半透明）は、何も描かず、描けた数に数える。
	int32 DrawShadowDepth( const FStaticModelDrawView& Model, int32 ModelAlpha, bool bTransient );
	FGeometryExecution& Run; // このSpanだけの3Dの状態と、借りた実行先。
	IRenderGeometry3D*& Geometry; // Run.Geometry の別名。
	FMatrix4x4& World; // Run.World の別名。
	FCamera& Camera; // Run.Camera の別名。
	FGeometryDrawState& State; // Run.State の別名。
	CVertexLighting& Lighting; // Run.Lighting の別名。
	FDrawFogData& Fog; // Run.Fog の別名。
	FDrawFogData& HeightFog; // Run.HeightFog の別名。
	FDrawTextureTransformData& TextureTransform; // Run.TextureTransform の別名。
	IShaderDrawSource*& ShaderSource; // Run.ShaderSource の別名。
	bool& bUseForwardPath; // Run.bUseForwardPath の別名。
	bool& bShadowCasting; // Run.bShadowCasting の別名。
	FMatrix4x4& LightViewProjection; // Run.LightViewProjection の別名。
	int32 ( &ShadowSlotMaps )[3]; // Run.ShadowSlotMaps の別名。
	int32& ReceiverSlot; // Run.ReceiverSlot の別名。
	int32 NumIndividualDraws = 0; // 描画先が受理した、通常の Forward 提出数。
};
