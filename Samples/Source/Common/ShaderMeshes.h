// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Types/Callable.h"
#include "Library/Framework/Render/Types/ShaderVertex.h"

//=============================================================================
// NShaderMeshes
//   シェーダーで描く見本（Shaders・PostEffects）で、シェーダーに渡す形（頂点とインデックス）。一度だけ作って、毎フレーム使い回す。
//   どれも、PrimitiveIndexedShader3D に渡す（EDrawPrimitive::Triangles）。頂点シェーダーが、自分の行列で動かす。
//=============================================================================
namespace NShaderMeshes
{
	// 頂点とインデックスの入れ物
	struct FMesh
	{
		TArray<FShaderVertex3D> Vertices;
		TArray<uint16> Indices;
	};

	// 半径 1 の球（中心が原点。経度 24 x 緯度 16 の分割）
	const FMesh& GetSphere();

	// ガラスの接写用の球。経度128、緯度80分割。
	const FMesh& GetDetailedSphere();

	// 一辺が 1 の立方体（中心が原点。面ごとの法線つき）
	const FMesh& GetCube();

	// 地面（y = 0 の水平な四角形。x と z は -GroundHalfSize〜GroundHalfSize。法線は上）
	const FMesh& GetGround();

	// 地面の広さ（片側。ワールドの単位）
	constexpr float32 GroundHalfSize = 40.0f;

	// 格子の面（x-z。中心が原点、一辺 HalfSize * 2 を Cells x Cells のますに分ける。頂点の数は ( Cells + 1 )^2 で、65,536 まで）。
	// Height が無ければ y = 0（法線は上）、あれば y = Height( x, z )（法線は高さの差から）。接線は +X、UV は 0〜1。
	// 頂点を動かすマテリアル（WorldPositionOffset）の水面・地形に使う。1 回の描画の上限より大きくても、CMaterial::DrawSurfaceMesh が分けて描く
	FMesh MakeGrid( float32 HalfSize, int32 Cells, const TCallable<float32( float32 X, float32 Z )>& Height = TCallable<float32( float32 X, float32 Z )>() );
}
