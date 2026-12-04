// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// computeプログラムが画像として読む空間の次元。
enum class EComputeTextureDimension : uint8
{
	Texture2D, // 二次元画像 (Texture2D / RWTexture2D)。
	Texture3D, // 三次元画像 (Texture3D)。読み取り専用で、ミップは1段。
};
