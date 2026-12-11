// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Framework/Asset/Gpu/Shader.h"
#include "Library/Framework/Asset/Texture/DynamicTexture.h"
#include "Library/Framework/Asset/Texture/PixelImage.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Render/AmbientOcclusion/AmbientOcclusion.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Deferred/GBuffer.h"
#include "Library/Framework/Render/Deferred/StaticModelGBufferPass.h"
#include "Library/Framework/Render/Mesh/StaticModelPassMesh.h"
#include "Library/Framework/Render/LightCulling/TileLightBuilder.h"
#include "Library/Framework/Render/LightCulling/TileLightGrid.h"
#include "Library/Math/Math.h"

//=============================================================================
// FDeferredDemoState
//   サンプル Deferred の、オブジェクトどうしで共有する状態（カメラ・キーで切り替える設定・シェーダー・描画先）。
//   シーンが 1 つ作って、各オブジェクトに TSharedPtr で渡す。
//=============================================================================
struct FDeferredDemoState
{
	// 3D を見せる範囲（画面の座標。ピクセル）。上の 80 は、見出しの分。場面は、この大きさの描画先に描いて、最後の合成で画面に貼る
	static constexpr int32 ViewLeft = 0;
	static constexpr int32 ViewTop = 80;
	static constexpr int32 ViewWidth = 1280;
	static constexpr int32 ViewHeight = 640;

	// 動く光の数（場面の定数の配列の大きさと同じ）。いちばん後ろの NumSpotLights 個は、スポットライト（残りは、点の光）
	static constexpr int32 NumLights = 64;
	static constexpr int32 NumSpotLights = 18;

	// ライトカリングのタイル 1 枚の大きさ（ピクセル）。画面を、この大きさの格子に分けて、タイルごとに、届く光の一覧を作る
	static constexpr int32 TileSize = 32;

	// 見せるもの（1 キー）: 仕上がり・地の色・法線・位置（深度から求めた位置を、模様にしたもの）・深度・自分で光る色・環境遮蔽（可視率）
	static constexpr int32 NumViewModes = 7;

	// 露出（Q / E キー）の範囲と、1 回押したときの倍率
	static constexpr float32 MinExposure = 0.25f;
	static constexpr float32 MaxExposure = 4.0f;
	static constexpr float32 ExposureStep = 1.25f;

	// 切り替えられる設定
	int32 ViewMode = 0;
	// 環境遮蔽（5 キー）を、環境光へ掛けるか。既定は掛けない（Forward と Deferred が同じ絵になる基準を保つ）。--deferred-ao で始めから掛ける。環境遮蔽の見せ方（6）は、掛けなくても見られる
	bool bAmbientOcclusion = false;
	// このフレームの環境遮蔽を、ライティングが読むか（記録できたとき）。false なら、可視率 1
	bool bOcclusionApplied = false;
	bool bDeferred = true;
	bool bTimeRunning = true;
	// タイルごとの光の一覧（Forward+ / Deferred+）を使うか。false なら、画素ごとに、全部の光を評価する（基準の経路）
	bool bTiles = true;
	// 光の一覧を、GPU（CTileLightBuilder。ピクセルシェーダー）で作るか。false なら、CPU で作った一覧（CTileLightGrid）を、動的な画像で渡す（--deferred-cpu-lights。基準）
	bool bGpuLights = true;
	// スポットライトを点けるか。検査用に、消せる（--deferred-no-spots）。消すと、スポットライトは、光らず、一覧にも入らない（絵に、スポットライトが効いていることを確かめる）
	bool bSpotLights = true;
	// クラスタ（タイル x 奥行きの層）1 つの一覧に入る光の数の上限（3 の倍数。溢れたクラスタは、全部の光を評価する）。--deferred-tile-capacity で変えられる
	int32 TileCapacity = 36;
	// 奥行きの層の数（1 は、画面だけを分けるタイル）。一覧の画像の大きさが変わるので、始めに決める（--deferred-slices）
	int32 NumSlices = 16;
	// 検査用: 一覧の統計を、ログに出す（--deferred-tile-stats）
	bool bLogTileStats = false;
	float32 Exposure = 1.0f;

	// メインのカメラ（場面の描画先の大きさ 1280 x 640 を映すものとして計算する）
	FCamera Camera;

	// サンプルを始めてからの時間（秒。3 キーで止まる）
	float32 Time = 0.0f;

	// 場面のシェーダー: 頂点シェーダー 1 つと、Forward で描くピクセルシェーダー 2 つ（物・地面）、G-buffer へ書くピクセルシェーダー 2 つ（物・地面）
	TSharedPtr<CShader> SceneVertex;
	TSharedPtr<CShader> ForwardObjectPixel;
	TSharedPtr<CShader> ForwardGroundPixel;
	TSharedPtr<CShader> GeometryObjectPixel;
	TSharedPtr<CShader> GeometryGroundPixel;
	// Deferred のライティング（ShaderRect で描く）と、画面への合成（トーンマップ）
	TSharedPtr<CShader> LightingPixel;
	// Deferred 経路の半透明（ライティングのあとの場面の色へ、G-buffer の深度で奥の画素を捨てながら重ねる）。Forward 経路は、物のピクセルシェーダーに、不透明度を出させて重ねる
	TSharedPtr<CShader> TransparentPixel;
	TSharedPtr<CShader> CompositePixel;

	// 固定モデルを表示するときに、各段の形状と両経路のシェーダーをシーン全体で共有する。
	FStaticModelPassMesh ModelMesh;
	CStaticModelGBufferPass ModelPass;
	// 広場のライトを使って固定モデルを直接照らす、比較用の画素シェーダー。
	TSharedPtr<CShader> ModelForwardPixel;
	// 拡散画像がある材質は t1 でその色を読む。t0 はライト一覧。
	TSharedPtr<CShader> ModelForwardTexturedPixel;
	// 拡散画像または頂点の被覆率で材質を切り抜く。
	TSharedPtr<CShader> ModelForwardMaskedPixel;

	// 描画先
	//   GBuffer: 地の色・法線・深度・自分で光る色（Deferred のジオメトリのパスが書く）
	//   SceneColor: 光を当てた場面の色（16 ビットの浮動小数点。1 を超える明るさが残る。Forward は、ここへ直接描くので、奥行きバッファを持つ）
	CGBuffer GBuffer;
	// タイルごとの光の一覧: CPU で作る一覧（TileGrid。統計と、CPU の経路のため。毎フレーム作る）を、8 ビット RGBA の画像（TileImage）へ詰めて、動的な画像（TileTexture）へ反映する（CPU の経路）。
	// GPU の経路は、TileBuilder が、ピクセルシェーダーで、同じ形式の画像（TileBuilder.GetTexture()）を描く
	CTileLightGrid TileGrid;
	// GPU の経路で、CPU の一覧（統計のため）を最後に作ってから数えたフレーム数
	int32 NumFramesSinceGrid = 0;
	CTileLightBuilder TileBuilder;
	FPixelImage TileImage;
	TSharedPtr<CDynamicTexture> TileTexture;
	TSharedPtr<CRenderTarget> SceneColor;
	// 画面の空間の環境遮蔽（計算シェーダー。DX12 だけ。作れなければ IsValid が false で、遮蔽なしの絵になる）
	CAmbientOcclusion Occlusion;

	// カメラが映す画面（場面の描画先）の大きさ
	FCameraViewport GetSceneViewport() const { return FCameraViewport { ViewWidth, ViewHeight }; }
};
