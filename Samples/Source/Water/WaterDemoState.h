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

	float32 Time = 0.0f;
	bool bTimeRunning = true;
	bool bDepthEnabled = true;   // 後ろの不透明な物までの距離（深度の画像）を、水へ渡すか。切ると、どこも深い水になる
	bool bBallVisible = true;    // 宙に浮かぶ水の玉（平面でない水）
	bool bFlatFloor = false;     // --water-flat: 底を平らにして、岩も置かない（水の深さを、解析的な値と比べる測定用）

	FCamera Camera;

	TSharedPtr<CMaterial> Water;   // 水（EngineContent/Materials/Surface/Water.gxmaterial）。平面にも、球にも使う
	TSharedPtr<CMaterial> Sand;    // 地面（市松模様の砂）
	TSharedPtr<CMaterial> Rock;    // 岩
	TSharedPtr<CMaterial> Debug;   // --water-debug-thickness: 後ろの不透明な物までの長さを、灰色で見せる（測定用）
	TSharedPtr<CMaterialEnvironmentMap> Environment;
	TSharedPtr<CMaterialSceneDepth> SceneDepth;
	TSharedPtr<CRenderTarget> SceneTarget;

	TArray<NShaderMeshes::FMesh> Terrain;   // 湖の底と岸（高さの場から作る。平面ではない）。一度に描ける大きさに収まるよう、小さな区画に分ける

	FCameraViewport GetSceneViewport() const { return FCameraViewport { ViewWidth, ViewHeight }; }
};
