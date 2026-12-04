// SPDX-License-Identifier: MIT
#pragma once

// 画像をcomputeで利用できるかを表す値。GPUや描画APIの型を公開しない。
struct FComputeTextureCapabilities
{
	// 2DのRGBA8をTexture2DのLoadから読めるか。
	bool bRGBA8Read = false;
	// 2DのRGBA8をRWTexture2Dから読み書きできるか。書き込みだけの能力とは区別する。
	bool bRGBA8ReadWrite = false;
	// 2DのR32Float（読み取れる深度など）をTexture2D<float>のLoadから読めるか。
	bool bR32FloatRead = false;
	// 2DのRGBA16FをTexture2D<float4>のLoadから読めるか。
	bool bRGBA16FRead = false;
	// 2DのRGBA16FをRWTexture2D<float4>から読み書きできるか。
	bool bRGBA16FReadWrite = false;
	// 2DのR32UIntをTexture2D<uint>から読めるか。
	bool bR32UIntRead = false;
	// 2DのR32UIntをRWTexture2D<uint>から読み書きできるか。
	bool bR32UIntReadWrite = false;
	// 3DのR16UIntをTexture3D<uint>から読めるか。
	bool bR16UIntRead3D = false;
	// 2DのR8UNormをTexture2D<float>から読めるか。
	bool bR8UNormRead = false;
	// 2DのR8UNormをRWTexture2D<float>から読み書きできるか。
	bool bR8UNormReadWrite = false;
	// 整数画像をsamplerで標本化・gatherできるか（Shader Model 6.7の拡張画像操作）。
	bool bIntegerSampling = false;
};
