// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Math/Matrix4x4.h"
#include "Library/Math/Vector4.h"

//=============================================================================
// Surface のマテリアルの、定数バッファの中身（HLSL の cbScene・cbObject と、同じ並び。MaterialHlsl.cpp の SurfaceDeclarations）
//   マテリアル（CMaterial）と、影のマップ（CMaterialShadowMap）が、同じ頂点シェーダーへ渡す。
//=============================================================================

// HLSL の cbScene
struct FMaterialSceneConstants
{
	FMatrix4x4 ViewProjection = FMatrix4x4::Identity;
	FVector4 LightDirection = FVector4( 0.0f, -1.0f, 0.0f, 0.0f );
	FVector4 CameraPosition = FVector4( 0.0f, 0.0f, 0.0f, 1.0f );
	FVector4 Time = FVector4( 0.0f, 0.0f, 0.0f, 0.0f );
	FVector4 LightColor = FVector4( 0.0f, 0.0f, 0.0f, 0.0f );        // rgb = 平行光の色、w = 点光源の数
	FVector4 SkyColor = FVector4( 0.0f, 0.0f, 0.0f, 0.0f );
	FVector4 GroundColor = FVector4( 0.0f, 0.0f, 0.0f, 0.0f );
	FVector4 AmbientColor = FVector4( 0.0f, 0.0f, 0.0f, 0.0f );
	FVector4 Environment = FVector4( 0.0f, 0.0f, 0.0f, 0.0f );       // 環境マップの 1 段の幅・高さ・段の数・明るさの倍率
	FVector4 PointLightPositions[4];                                  // xyz = 位置、w = 半径
	FVector4 PointLightColors[4];
	FMatrix4x4 ShadowViewProjection = FMatrix4x4::Identity;
	FVector4 ShadowOptions = FVector4( 0.0f, 0.0f, 0.0f, 0.0f );     // 影のマップの大きさ・深度のずらし・法線の向きのずらし
	FVector4 CameraForward = FVector4( 0.0f, 0.0f, 1.0f, 0.0f );     // xyz = カメラが向く向き（長さ 1）、w = 正射影なら 1
	FVector4 OpaqueDepth = FVector4( 0.0f, 1.0f, 1.0f, 0.0f );       // x = 後ろの不透明な物の深度の画像があれば 1、y・z = その画像の大きさ / 描く先の大きさ（幅・高さ）、w の下位二ビットはガラスの手前・奥の境界の有無
	FVector4 ReflectionOrigin = FVector4( 0.0f, 0.0f, 0.0f, 0.0f ); // xyz は六面の撮影位置。w が 1 なら透過光を除いたガラスの反射を記録する。
	FVector4 WaterDepthRange = FVector4( 0.0f, 1.0f, 0.0f, 0.0f ); // xy はこのガラス群に含める水の手前と奥の距離 / Far。
};

// HLSL の cbObject
struct FMaterialObjectConstants
{
	FMatrix4x4 World = FMatrix4x4::Identity;
	FVector4 Color = FVector4( 1.0f, 1.0f, 1.0f, 1.0f );
	FVector4 Options = FVector4( 0.0f, 0.0f, 0.0f, 0.0f ); // y はモデルの不透明度、z が 1 なら一枚の板ガラス。
};
