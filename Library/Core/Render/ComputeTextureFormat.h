// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// computeプログラムで扱う画像の画素形式。
enum class EComputeTextureFormat : uint8
{
	RGBA8, // 4成分のRGBA8 (float4 / unorm float4)。従来の二項目指定の既定値。
	R32Float, // 1成分の32bit浮動小数点 (float)。読み取れる深度などのRead専用。
	RGBA16F, // 4成分の16bit浮動小数点 (float4)。HDR描画・compute読み書き用。
	R32UInt, // 1成分の32bit符号なし整数 (uint)。computeで使うデータ画像。
	R16UInt, // 1成分の16bit符号なし整数 (uint)。三次元のルックアップテーブルの読み取り用。
	R8UNorm, // 1成分の8bit正規化 (float)。可視率のような単一チャンネルの書き込みと読み取り。
};
