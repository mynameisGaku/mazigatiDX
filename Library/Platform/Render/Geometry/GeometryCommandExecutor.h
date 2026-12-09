// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Render/IRenderGeometry3D.h"
#include "Library/Core/Interfaces/Render/ITextureDrawSource.h"
#include "Library/Core/Interfaces/Render/IGeometryBufferSource.h"
#include "Library/Core/Interfaces/Render/IStaticModelSource.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Draw/DrawCommand.h"
#include "Library/Core/Interfaces/Render/IShaderDrawSource.h"
#include "Library/Platform/Render/Geometry/GeometryExecution.h"
#include "Library/Platform/Render/Geometry/GeometryForwardMesh.h"
#include "Library/Platform/Render/Geometry/GeometryModelCommands.h"
#include "Library/Platform/Render/Geometry/GeometryOcclusionCulling.h"
#include "Library/Platform/Render/Geometry/GeometryShapeBatch.h"
#include "Library/Platform/Render/Geometry/GeometryShapeCommands.h"
#include "Library/Platform/Render/Geometry/GeometryStateCommands.h"
#include "Library/Platform/Render/Geometry/GeometryVertexSubmitter.h"
#include "Library/Platform/Render/Geometry/VertexLighting.h"

// カメラ・ワールド・深度を共通命令から解釈する。GPUやImGuiには依存しない。
// 命令の系統ごとの役割（状態・図形・静的モデル）と、頂点の提出・GPUで描く共有メッシュの役割へ、振り分ける。状態は、このSpanだけの FGeometryExecution に集める。
class CGeometryCommandExecutor
{
public:
	// 呼び出した命令を扱ったか。未対応・不正はSpanを中止するため区別する。
	using EResult = EGeometryCommandResult;
	// Geometryは借用。nullptrでも状態命令は読めるが、描画は失敗する。
	explicit CGeometryCommandExecutor( IRenderGeometry3D* InGeometry, ITextureDrawSource* InTextures = nullptr, IGeometryBufferSource* InBuffers = nullptr, IStaticModelSource* InModels = nullptr );
	// 役割が状態を借りているので、複写・移動しない。
	CGeometryCommandExecutor( const CGeometryCommandExecutor& ) = delete;
	CGeometryCommandExecutor& operator=( const CGeometryCommandExecutor& ) = delete;
	// 影の描画に使う、シェーダーの実行先（nullptrなら、影の絵を描けず、影も受けられない）。
	// （描画の状態や実行先を替えるものは、まとめた立体図形があれば、替える前に描く。状態が替わる前の図形を、替わったあとの状態で描かないため。）
	void SetShaderSource( IShaderDrawSource* InSource );
	// 影の絵を描く間だけ呼ぶ。以降の3D図形は、画面でなく、光から見た深度として、いまの描画先（影の絵）へ描く。
	void BeginShadowCasting( const FMatrix4x4& InLightViewProjection );
	void EndShadowCasting();
	// 影を受ける: スロット Slot（0〜2）に、影の絵 ShadowMap を使う。ShadowMap が負なら、そのスロットを外す。使うのは、使っているスロットのうち、いちばん小さいもの。
	void SetShadowReceiver( int32 Slot, int32 ShadowMap );
	// いまのカメラ。
	const FCamera& GetCamera() const { return Run.Camera; }
	// いまの3Dの実行先（描画先）。
	IRenderGeometry3D* GetGeometry() const { return Run.Geometry; }
	// いまの深度・表裏などの状態。
	const FGeometryDrawState& GetState() const { return Run.State; }
	// ShaderQuad3Dの四角形を、クリップ座標つきの頂点（三角形のリスト）にする。カメラ・ワールド行列・向きの決め方は、Quad3Dと同じ。失敗はfalse（Outを保つ）。
	bool BuildShaderQuad( const FDrawShaderQuad3DData& Data, TArray<FDrawShaderVertex3D>& Out );
	// 描画先が替わったとき、3Dの実行先を差し替える（状態・カメラ・ライトは保つ）。nullptrなら、描画は失敗する。
	void SetGeometry( IRenderGeometry3D* InGeometry );
	// 以降の描画の、描画先との混ぜ方（合成するときだけ使う）。
	void SetBlend( EGeometryBlend Blend );
	// 以降の描画の、利用者が決めた混ぜ方の係数（Blend が Custom のときに使う）。
	void SetCustomBlend( const FGeometryCustomBlend& Blend );
	// 1命令を検査して実行する。Stateはこのインスタンス内だけに閉じる。
	EResult Execute( const FDrawCommandView& View, FDrawRgb Bright, int32 Alpha, bool bAlphaBlend );
	// 静的モデルを 1 つ描く（アニメーションの時間と配置を設定してから、いまの姿で描く）。Alpha・bAlphaBlend は、Execute へ渡された値。
	EResult DrawModel( const FDrawModelData& Data, int32 Alpha, bool bAlphaBlend );
	// 現在の配置で固定姿勢を描く。モデル登録へのアクセスや更新は行わない。
	EResult DrawModelView( const FStaticModelDrawView& Model, int32 Alpha, bool bAlphaBlend );
	// 変形済みモデルを指定した配置で描き、描画状態を戻す。
	EResult DrawModelViewAt( const FStaticModelDrawView& Model, const float32 ( &Matrix )[12], int32 Alpha, bool bAlphaBlend );
	// 変形済みビューと材質画像を描画前に検査する。
	bool ValidateModelView( const FStaticModelDrawView& Model ) const { return ModelCommands.ValidateModelView( Model ); }
	// 検査後に変更していないビューの一範囲を指定配置で描く。
	EResult DrawValidatedModelSectionAt( const FStaticModelDrawView& Model, int32 SectionIndex, const float32 ( &Matrix )[12], int32 Alpha, bool bAlphaBlend );
	// GPU が変換と光を計算する経路（共有のメッシュを GPU に置く）を、使ってよいか（影・フォグ・画素ごとの光などは、CPU の経路で描く）。
	void SetForwardPath( bool bEnable );
	// 立体図形（立方体・球・カプセル・円錐）の面の半透明を、DxLib と同じく、アルファの 2 乗で描くか。DxLib は、この 4 つだけ、指定したアルファを 2 乗で効かせる（実測: 64 -> 0.06、130 -> 0.26、200 -> 0.61）。三角形・線・点・画像・モデルは、指定どおり。
	void SetSolidShapeAlphaSquared( bool bEnable ) { Run.bSolidShapeAlphaSquared = bEnable; }
	// 3D の線（Line3D・図形の線・線のリスト）を、DxLib と同じく、幅約 1.37 画素の長方形で描くか（実測: DxLib は、画素の中心が、線から 0.686 画素以内の画素を塗る）。線の頂点バッファの描画は、そのまま。
	void SetWideLines( bool bEnable ) { Run.bWideLines = bEnable; }
	// 視野の完全に外にある図形（立方体・球・カプセル・円錐・三角形・線）を、描かずに省くか（既定は省く。--no-view-culling でも切れる）。影の絵を描く間は、省かない。
	void SetViewCulling( bool bEnable ) { Run.bViewCulling = bEnable; }
	// 視野の外で、描かずに省いた図形の数（検査と測定のため）。
	int32 GetNumCulledDraws() const { return Run.NumCulledDraws; }
	// 同じフレームの遮蔽カリングに使う、覚えた面（借用。Span をまたいで、呼び出し側が持つ）。nullptr なら、遮蔽カリングをしない（既定）。
	// 覚えた面は、描画先の深度のバージョン（IRenderGeometry3D::GetDepthVersion）が、この実行側の描画のほかの理由で進んだら、忘れる（バージョンを知らない描画先では、使わない）。
	void SetOcclusionBuffer( CGeometryOcclusionBuffer* InBuffer );
	// 先に描いた面に完全に隠れる図形（立方体・球・カプセル・円錐・三角形・線）・モデル・メッシュを、描かずに省くか（覚えた面があるときだけ働く。既定は省く。--no-occlusion-culling でも切れる）。影の絵を描く間は、省かない。
	void SetOcclusionCulling( bool bEnable ) { Run.bOcclusionCulling = bEnable; }
	// 先に描いた面に隠れて、描かずに省いた数（検査と測定のため）。
	int32 GetNumOccludedDraws() const { return Run.NumOccludedDraws; }
	// 続けて来た、同じ状態の、面を塗る立体図形（立方体・球・カプセル・円錐）を、1 回の描画にまとめるか（既定は、まとめない。図形ごとに、すぐ描く）。
	// まとめるときは、命令の列を実行する側が、まとめられない命令（CanBatchShape が false）の前と、列の終わりに、FlushShapeBatch を呼ぶこと（呼ばないと、まとめた図形が描かれない）。Execute も、まとめられない命令の前に、自分で出す。
	void SetShapeBatching( bool bEnable ) { Batch.SetEnabled( bEnable ); }
	// 命令が、まとめられる種類（面を塗る立体図形）か。
	bool CanBatchShape( const FDrawCommandView& View ) const;
	// まとめた図形を、1 回の描画として出す（まとめたものが無ければ、何もしない）。
	void FlushShapeBatch();
	// 続く不透明の固定モデルを共有メッシュごとにまとめる。既定は個別に描く。
	void SetForwardMeshInstancing( bool bEnable );
	// 描画先や状態を変更する前と、命令列の終わりで、それまでの個体を出す。
	void FlushForwardMeshInstances();
	// 記録済みの個別 Forward 描画数。
	int32 GetNumIndividualForwardMeshDraws() const { return Forward.GetNumIndividualDraws(); }
	// 実際にインスタンシングで記録できた描画数。
	int32 GetNumForwardMeshInstanceDraws() const { return ModelCommands.GetNumInstancedDraws(); }
	// その描画に含まれたモデル個体数。
	int32 GetNumForwardMeshInstances() const { return ModelCommands.GetNumInstancedModels(); }
	// 画像番号から描画用の矩形を取得する窓口（無ければ nullptr）。
	ITextureDrawSource* GetTextures() const { return Run.Textures; }
	// 借用している静的モデルの窓口（無ければ nullptr）。
	IStaticModelSource* GetModels() const { return Run.Models; }

private:
	FGeometryExecution Run; // このSpanだけの3Dの状態と、借りた実行先。役割が共有する。
	CGeometryOcclusionCulling Occlusion; // 遮蔽カリングの、追跡する操作の範囲と、深度を上げうる描画・深度の消去で忘れること。
	CGeometryForwardMesh Forward; // GPU が変換と光を計算する共有メッシュの経路。
	CGeometryVertexSubmitter Submitter; // 頂点の提出（ワールドからクリップ座標・光・フォグ・影）。
	CGeometryShapeBatch Batch; // 続けて来た、面を塗る立体図形の三角形を、1 回の描画にまとめる。
	CGeometryStateCommands StateCommands; // カメラ・ワールド・深度・ライト・フォグなどの状態の命令。
	CGeometryShapeCommands ShapeCommands; // 3Dの図形の命令。
	CGeometryModelCommands ModelCommands; // 静的モデル・メッシュの命令。
};
