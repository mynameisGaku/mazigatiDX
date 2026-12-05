// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/ArrayView.h"
#include "Library/Core/Render/BufferResourceHandle.h"
#include "Library/Core/Render/ComputeDispatch.h"
#include "Library/Core/Render/ComputeTextureView.h"
#include "Library/Core/Render/TextureResourceHandle.h"

struct FDrawCommandView;

// Dispatch 命令の固定部。後ろに、NumDispatches 個の FDrawDispatchEntryData が、それぞれの中身（バッファ・画像・ミップ範囲）を連れて続く。
struct FDrawDispatchData
{
	int32 NumDispatches = 0; // 同じ命令で、順に提出する計算の数。
};

// 計算 1 回分の固定部。後ろに、バッファの番号（2 ワードずつ）、画像の番号（2 ワードずつ）、ミップ範囲つきの画像（4 ワードずつ）がこの順に続く。
struct FDrawDispatchEntryData
{
	uint64 Pipeline = 0; // FComputePipelineHandle の番号。
	uint32 GroupsX = 0; // X 方向のグループ数。
	uint32 GroupsY = 1; // Y 方向のグループ数。
	uint32 GroupsZ = 1; // Z 方向のグループ数。
	int32 NumBuffers = 0; // 続くバッファの数。
	int32 NumTextures = 0; // 続く画像の数。
	int32 NumTextureViews = 0; // 続くミップ範囲つきの画像の数。
};

// 取り出した計算の並び。Dispatches が指す配列は、この値が持つ（寿命はこの値と同じ）。
struct FDecodedDispatches
{
	TArray<FComputeDispatch> Dispatches; // 提出できる形の計算。
	TArray<FBufferResourceHandle> Buffers; // Dispatches が借りるバッファの番号。
	TArray<FTextureResourceHandle> Textures; // Dispatches が借りる画像の番号。
	TArray<FComputeTextureView> TextureViews; // Dispatches が借りるミップ範囲つきの画像。
};

// Dispatch 命令の書き込みと読み出し。命令を記録したあとに、元の配列やハンドルの置き場を手放せるように、番号を命令の中へ写す。
namespace NDrawDispatch
{
	constexpr int32 MaxDispatches = 64; // 1 命令に入れられる計算の数。
	constexpr int32 MaxResourcesPerDispatch = 64; // 1 回の計算が持てる、バッファ・画像・ミップ範囲つきの画像それぞれの数。

	// Dispatches を命令の中身（ヘッダーの次のワードから）へ書く。空・多すぎる・無効なパイプライン・命令の大きさの上限を超える場合は、何も書かず false。
	bool Encode( TArrayView<const FComputeDispatch> Dispatches, TArray<uint32>& OutWords );
	// 命令の長さと、中身の個数の整合を調べて、提出できる形へ取り出す。壊れた命令は false（Out は空）。
	bool Decode( const FDrawCommandView& Command, FDecodedDispatches& Out );
}
