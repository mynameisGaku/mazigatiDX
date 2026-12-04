// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Render/ComputeTextureAccess.h"
#include "Library/Core/Render/ComputeTextureDimension.h"
#include "Library/Core/Render/ComputeTextureFormat.h"

// プログラムの画像の場所と用途。GPUのdescriptorやアドレスは含めない。
struct FComputeTextureSlot
{
	// Readはt0〜127、ReadWriteはu0〜63の番号。同じ名前空間ではbufferと重ねない。
	uint32 Binding = 0;
	// シェーダーの画像宣言と照合する用途。
	EComputeTextureAccess Access = EComputeTextureAccess::Read;
	// シェーダーの画像成分型と照合する形式。従来の二項目指定はRGBA8として維持する。
	EComputeTextureFormat Format = EComputeTextureFormat::RGBA8;
	// シェーダーの画像配列の要素数。1は配列でない画像。2以上は書き込み画像だけで、dispatchはTextureViewsに要素の数だけ並べる（使わない要素はTextureが無効値のview。何も書かない）。
	uint32 ArrayCount = 1;
	// シェーダーの画像宣言と照合する次元。三次元は読み取り専用のR16UIntだけで、ArrayCountは1。
	EComputeTextureDimension Dimension = EComputeTextureDimension::Texture2D;
};
