// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Render/DrawVertex3D.h"
#include "Library/Core/Memory/SharedPtr.h"

template<typename T> class TArray;
struct FStaticModelLodLevel;
struct FStaticModelMeshletData;

// 静的モデルの連続した材質範囲。画像の番号はモデルが所有する借用値。
struct FStaticModelDrawSection
{
	int32 FirstIndex = 0; // index列の先頭。
	int32 NumIndices = 0; // 三角形のindex数。
	int32 Texture = -1; // 拡散画像。負なら画像なし。
	int32 MaterialIndex = -1; // 元モデルの材質番号。不明な描画は負値。
	float32 OpacityCutoff = -1.0f; // 不透明度がこの値未満の画素を除く。0～1で指定し、-1なら切り抜かない。
	bool bTranslucent = false; // 材質が半透明合成を明示したか。切り抜きとは同時に指定できない。
};

// GPU スキニングで使える骨の行列の数の上限（EngineContent/Shaders/DX12/ForwardMesh.hlsl の g_Bones の大きさと同じ）。
constexpr int32 MaxStaticModelSkinBones = 256;

// GPU スキニング用の、頂点ごとの骨と重み（ForwardMesh.hlsl の SkinVertex と同じ並び。24 バイト）。重みの合計は 1。
struct FStaticModelSkinVertex
{
	uint16 Bones[4] = { 0, 0, 0, 0 };                    // 骨の行列の番号（FStaticModelDrawView::BoneMatrices の並び）。使わない枠は 0（重みも 0）。
	float32 Weights[4] = { 0.0f, 0.0f, 0.0f, 0.0f };     // 骨ごとの重み。
};
static_assert( sizeof( FStaticModelSkinVertex ) == 24, "FStaticModelSkinVertex must match the 24-byte SkinVertex of ForwardMesh.hlsl" );

// 不変形状と個体の不透明度。VertexOwner があればビューのコピーも形状の寿命を保持する。
// SkinVertices があるときは、GPU スキニングのビュー: Vertices は、骨の変形の前の頂点（基準の姿。形状を足したもの）で、骨の行列（BoneMatrices）で GPU が変形する。
// 頂点の版（MeshVersion）は、骨の動きでは変わらない（頂点・添字が変わるときだけ変わる）ので、GPU のメッシュは置いたまま使い回される。
struct FStaticModelDrawView
{
	const FDrawVertex3D* Vertices = nullptr; // フレーム変換済み・モデル配置前の頂点。
	int32 NumVertices = 0; // 頂点数。
	const uint32* Indices = nullptr; // 三角形の参照順。
	int32 NumIndices = 0; // index数。
	const FStaticModelDrawSection* Sections = nullptr; // 全indexを隙間なく覆う材質範囲。
	int32 NumSections = 0; // 範囲の数。
	float32 Opacity = 1; // 個体ごとの不透明度。
	uint64 MeshKey = 0; // 頂点の置き場（GPU の共有メッシュ）の識別。0 なら、GPU に置いて使い回さない。
	uint64 MeshVersion = 0; // 頂点の中身の版（変わったら、置き直す）。
	TSharedPtr<const FDrawVertex3D> VertexOwner; // 頂点へ別名参照し、形状と所有画像を描画中保持する。空なら従来の借用。
	const FStaticModelSkinVertex* SkinVertices = nullptr; // GPU スキニング: Vertices と同じ数の、骨と重み。nullptr なら、Vertices は変形済み。
	const float32* BoneMatrices = nullptr;                // GPU スキニング: NumBones 個の骨の行列。1 つは、3 つの float4（行列の 1〜3 列。xyz = 回転拡大、w = 移動）。
	int32 NumBones = 0;                                   // 骨の行列の数（1 〜 MaxStaticModelSkinBones）。
	TSharedPtr<const float32> SkinOwner;                  // 骨の行列へ別名参照し、描画中保持する。
	bool bHasBounds = false;                              // BoundsMin / BoundsMax が使える（頂点がすべて有限で、箱を作れた）。false なら、視野の外の判定をせずに描く。
	float32 BoundsMin[3] = { 0.0f, 0.0f, 0.0f };          // この姿（骨の変形のあと）のすべての頂点を包む、軸に平行な箱の小さい側。モデルの手元の座標（配置の前）。包むだけで、ぴったりとは限らない。
	float32 BoundsMax[3] = { 0.0f, 0.0f, 0.0f };          // 同じ箱の大きい側。
	bool bRigidSharedGeometry = false; // VertexOwner と一緒に保持できる、有効期間中に変形しない共有形状。
	const FStaticModelMeshletData* MeshletData = nullptr; // VertexOwner が保持する固定形状の分割。変形後のビューでは空。
	TSharedPtr<const TArray<FStaticModelLodLevel>> LodLevels; // 基準形状の下位段を保持する。単一段・変形中・下位段自身のビューでは空。

	// 非空の描画範囲が、頂点と一緒に添字・材質の寿命を保持するか確認する。
	bool HasOwnedGeometry() const { return VertexOwner && VertexOwner.Get() == Vertices && Indices && Sections && NumVertices > 0 && NumIndices > 0 && NumSections > 0; }
};
