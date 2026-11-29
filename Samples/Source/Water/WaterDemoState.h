// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Material/Material.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Math/Math.h"
#include "Source/Common/ShaderMeshes.h"

//=============================================================================
// FWaterDemoState
//   サンプル Water の、オブジェクトどうしで共有する状態（カメラ・マテリアル・深度の画像・形）。シーンが 1 つ作って、各オブジェクトに TSharedPtr で渡す。
//=============================================================================
struct FWaterDemoState
{
	// 3D を見せる範囲（画面の座標。ピクセル）。上の 80 は、見出しの分
	static constexpr int32 ViewLeft = 0;
	static constexpr int32 ViewTop = 80;
	static constexpr int32 ViewWidth = 1280;
	static constexpr int32 ViewHeight = 640;

	// 湖の水面（細かい格子。頂点の波が、なめらかに動くよう、頂点の間隔 0.25）
	static constexpr float32 LakeHalfSize = 16.0f;
	static constexpr int32 LakeCells = 128;
	static constexpr float32 LakeSpacing = LakeHalfSize * 2.0f / static_cast<float32>( LakeCells );

	float32 Time = 0.0f;
	bool bTimeRunning = true;
	bool bDepthEnabled = true;   // 後ろの不透明な物までの距離（深度の画像）を、水へ渡すか。切ると、どこも深い水になる
	bool bBallVisible = true;    // 宙に浮かぶ水の玉（平面でない水）
	bool bFlatFloor = false;     // --water-flat: 底を平らにして、岩も置かない（水の深さを、解析的な値と比べる測定用）

	FCamera Camera;

	TSharedPtr<CMaterial> Water;        // 水（EngineContent/Materials/Surface/Water.gxmaterial）
	TSharedPtr<CMaterial> WaterSurface; // 湖: 水のインスタンス（MeshSpacing に頂点の間隔を入れて、格子より短い波を消す）
	TSharedPtr<CMaterial> WaterBall;    // 水の玉: 水のインスタンス（平面でないので、頂点の波の高さ WaveHeight を 0 にする。色・深さ・細かい波は、そのまま）
	TSharedPtr<CMaterial> Sand;    // 地面（市松模様の砂）
	TSharedPtr<CMaterial> Rock;    // 岩
	TSharedPtr<CMaterial> Debug;   // 測定用: --water-debug-thickness（後ろの不透明な物までの長さを灰色で）・--water-debug-waves（頂点の波の高さと法線を色で）
	TSharedPtr<CMaterialEnvironmentMap> Environment;
	TSharedPtr<CMaterialSceneDepth> SceneDepth;
	TSharedPtr<CRenderTarget> SceneTarget;

	NShaderMeshes::FMesh Terrain;   // 湖の底と岸（高さの場から作る格子。平面ではない）
	NShaderMeshes::FMesh Lake;      // 湖の水面（平らな格子。頂点の波で動かす）

	FCameraViewport GetSceneViewport() const { return FCameraViewport { ViewWidth, ViewHeight }; }
};
