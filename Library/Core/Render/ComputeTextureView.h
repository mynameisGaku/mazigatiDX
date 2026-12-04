// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Render/TextureResourceHandle.h"

// 計算シェーダーに渡す画像のミップ範囲。連続した読み取り範囲、または書き込み用の1段を選ぶ。
struct FComputeTextureView
{
	FTextureResourceHandle Texture; // 画像の所有者から取得した番号。
	uint32 FirstMip = 0; // 0が元の寸法の段。
	uint32 MipCount = 1; // FirstMipから見せる段数。0は無効。
};
