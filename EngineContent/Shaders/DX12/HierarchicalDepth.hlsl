// SPDX-License-Identifier: MIT

// 深度を書き込んだパスが使用した単一サンプルの D32 を読む。
Texture2D<float> SourceDepth : register(t0);
// 各段は元画像の 2×2、4×4、… の範囲で最も遠い深度を保つ。
RWByteAddressBuffer Levels : register(u0);

cbuffer Reduction : register(b0)
{
	uint2 SourceSize; // 縮小する前の段の寸法。
	uint SourceBase; // 前段の先頭要素番号。最初の段は 0xffffffff。
	uint DestBase; // 書き込む段の先頭要素番号。
};

// 深度として信頼できない値は最も遠い 1 にする。その画素を含む領域が遮蔽物になることを防ぐ。
uint ReadDepth(uint2 pixel)
{
	uint value = 0u; // この画素の有効な深度か、保守的な最遠値。
	[branch]
	if (SourceBase == 0xffffffffu)
	{
		uint bits = asuint(SourceDepth.Load(int3(pixel, 0))); // 非正規化数を含む非負の深度を、ビット列の順で比べる。
		value = bits == 0x80000000u ? 0u : min(bits, 0x3f800000u);
	}
	else
	{
		value = Levels.Load(4u * (SourceBase + pixel.y * SourceSize.x + pixel.x));
	}
	return value;
}

[numthreads(8, 8, 1)]
void ReduceDepthCS(uint3 id : SV_DispatchThreadID)
{
	uint2 destSize = (SourceSize + 1u) >> 1; // 奇数の端には独立した最後のタイルを残す。
	if (any(id.xy >= destSize))
	{
		return;
	}
	uint2 topLeft = id.xy << 1; // 入力の 2×2 領域の左上。
	uint2 bottomRight = min(topLeft + 1u, SourceSize - 1u); // 幅または高さが 1 の場合も画像内だけを読む。
	uint farthest = max(max(ReadDepth(topLeft), ReadDepth(uint2(bottomRight.x, topLeft.y))), max(ReadDepth(uint2(topLeft.x, bottomRight.y)), ReadDepth(bottomRight)));
	Levels.Store(4u * (DestBase + id.y * destSize.x + id.x), farthest);
}
