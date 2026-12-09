// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Render/IGeometryBufferSource.h"
#include "Library/Core/Interfaces/Render/IRenderGeometry3D.h"
#include "Library/Core/Interfaces/Render/IShaderDrawSource.h"
#include "Library/Core/Interfaces/Render/IStaticModelSource.h"
#include "Library/Core/Interfaces/Render/ITextureDrawSource.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Draw/DrawCommand.h"
#include "Library/Platform/Render/Geometry/VertexLighting.h"

class CGeometryOcclusionBuffer;

// 呼び出した命令を扱ったか。未対応・不正はSpanを中止するため区別する。
enum class EGeometryCommandResult : uint8
{
	NotHandled, // この実行側の命令ではない。
	Executed, // 状態を更新または描画を記録した。
	Rejected, // 不正・未対応・GPU準備の失敗。
};

// 3Dの命令の実行が共有する、このSpanだけの状態（ワールド・カメラ・深度と表裏・ライト・フォグ・影・借りた実行先）。役割ごとのクラスが、これを共有する。
struct FGeometryExecution
{
	// Geometry・Textures・Buffers・Models は借用。同期実行中だけ生存させる。Geometry が nullptr でも状態命令は読めるが、描画は失敗する。
	FGeometryExecution( IRenderGeometry3D* InGeometry, ITextureDrawSource* InTextures, IGeometryBufferSource* InBuffers, IStaticModelSource* InModels );

	ITextureDrawSource* Textures; // 登録済み画像を同期実行中だけ借りる。
	IStaticModelSource* Models; // 同期実行中だけ借りる静的モデル。
	IGeometryBufferSource* Buffers; // 登録済みのローカル形状を借りる。
	IRenderGeometry3D* Geometry; // 借用するGPU実行先。
	FMatrix4x4 World; // 現在のワールド行列。
	FCamera Camera; // 現在のカメラ。
	FGeometryDrawState State; // 現在の深度と表裏。
	CVertexLighting Lighting; // このSpanだけのライティング（光）の状態。
	FDrawFogData Fog; // このSpanだけの距離フォグ（Modeが0なら、なし）。
	FDrawFogData HeightFog; // このSpanだけの高さフォグ（Modeが0なら、なし）。
	FDrawTextureTransformData TextureTransform; // このSpanだけの画像の変換（Enabledが0なら、なし）。
	bool bAnisotropicFilter = false; // 画像の補間が、異方性か。
	int32 AnisotropyLevel = 16; // 異方性の最大の強さ（1 〜 16）。
	IShaderDrawSource* ShaderSource = nullptr; // 影の描画に使うシェーダーの実行先（借用）。
	bool bSolidShapeAlphaSquared = false; // 立体図形（立方体・球・カプセル・円錐）の半透明のアルファを、2 乗で効かせるか（DxLib と同じ見た目にするとき）。
	bool bWideLines = false; // 3D の線を、DxLib と同じ太さ（幅約 1.37 画素の長方形）で描くか（DxLib と同じ見た目にするとき。しないと、幅 1 画素のふつうの線）。
	bool bUseForwardPath = true; // GPU が変換と光を計算する経路を使うか（比べるためと、検査のために切れる）。
	bool bViewCulling = true; // 視野の完全に外にある図形を、描かずに省くか（比べるためと、検査のために切れる。--no-view-culling でも切れる）。
	int32 NumCulledDraws = 0; // 視野の外で、描かずに省いた図形の数（検査と測定のため）。
	bool bViewProjectionValid = false; // ViewProjection が、いまのカメラと描画先の大きさのものか（カメラの命令で false に戻る）。
	bool bViewProjectionUsable = false; // いまのカメラが使えるか（使えないとき、視野の判定はしない）。
	int32 ViewProjectionWidth = 0; // ViewProjection を作ったときの、描画先の幅。
	int32 ViewProjectionHeight = 0; // ViewProjection を作ったときの、描画先の高さ。
	FMatrix4x4 ViewProjection; // 視野の判定に使う、ビュー・射影・画面のずれをまとめた行列。
	float64 ViewProjectionMagnitude[4][4] = {}; // ビュー・射影・画面のずれの、成分の絶対値の行列どうしの積（|V| |P| |S|）。GPU と計算の順序が違うことによる丸めの差を、見積もるのに使う。
	uint64 ViewProjectionSerial = 0; // ViewProjection を作り直すたびに進む番号（作り置きの変換が古くないかを確かめる）。
	CGeometryOcclusionBuffer* Occlusion = nullptr; // 同じフレームの遮蔽カリングの、覚えた面（借用。Span をまたいで、実行側の外が持つ）。nullptr なら、遮蔽カリングをしない。
	bool bOcclusionCulling = true; // 先に描いた面に完全に隠れる図形を、描かずに省くか（比べるためと、検査のために切れる。--no-occlusion-culling でも切れる）。
	int32 NumOccludedDraws = 0; // 先に描いた面に隠れて、描かずに省いた図形の数（検査と測定のため）。
	int32 OcclusionTrackingDepth = 0; // 遮蔽カリングが追跡している操作の、入れ子の深さ（0 なら、追跡の外。覚えた面は使わない）。
	bool bShadowCasting = false; // 影の絵を描いているか。
	FMatrix4x4 LightViewProjection; // 影の絵を描くときの、光から見た行列。
	int32 ShadowSlotMaps[3] = { -1, -1, -1 }; // スロットごとの、使っている影の絵。
	int32 ReceiverSlot = -1; // 影を受けるスロット（-1 は、受けない）。
	TArray<FMatrix4x4> WorldStack; // このSpanだけの変換の積み重ね。
	TArray<FCamera> CameraStack; // このSpanだけのカメラの積み重ね。
};
