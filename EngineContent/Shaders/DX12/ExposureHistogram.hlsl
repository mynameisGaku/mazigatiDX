// SPDX-License-Identifier: MIT
// 3D が触れた割合と輝度の対数の和を、明るさ別に集計する。
Texture2D<float4> scene : register(t0);
RWStructuredBuffer<float2> partials : register(u0); // 1 群につき 64 区間。群をまたぐ加算は次の処理で行う。
RWTexture2D<float2> measured : register(u1); // 順応に渡す対数輝度と有効な測光の印。
cbuffer Metering : register(b0)
{
	float lowFraction; // 暗い側から数えた開始位置。
	float highFraction; // 暗い側から数えた終了位置。
	float useMask; // 白一色では補間を省く。
	float padding; // 次の 16 バイト境界から 12 × 12 点の重みを読む。
	uint4 mask0; // 左上から行順に 16 点ずつ。ルート定数の読み取り位置は固定する。
	uint4 mask1; // 16～31 番。
	uint4 mask2; // 32～47 番。
	uint4 mask3; // 48～63 番。
	uint4 mask4; // 64～79 番。
	uint4 mask5; // 80～95 番。
	uint4 mask6; // 96～111 番。
	uint4 mask7; // 112～127 番。
	uint4 mask8; // 128～143 番。
};

groupshared uint4 maskWords[9]; // 画素ごとに異なる位置を読むため、群内で共有する。
groupshared uint weights[64]; // 群内の面積を 1/4096 単位で集計する。
groupshared int logSums[64]; // 面積に輝度の対数を掛けてから固定小数で集計する。
groupshared float2 distribution[64]; // 各区間の対数輝度の和と重みの和。

// 描画命令の 1 点を取り出し、0～1 の重みに戻す。
float ReadWeight(uint2 cell)
{
	uint index = cell.y * 12 + cell.x;
	uint word = maskWords[index >> 4][(index >> 2) & 3];
	return ((word >> (8 * (index & 3))) & 255u) / 255.0;
}

// 画面の左上を原点にして双一次補間する。外側は端の値で止める。
float MaskWeight(float2 uv)
{
	float2 pos = clamp(uv * 12.0 - 0.5, 0.0, 11.0);
	uint2 a = (uint2)pos;
	uint2 b = min(a + 1, uint2(11, 11));
	float2 t = frac(pos);
	float top = lerp(ReadWeight(a), ReadWeight(uint2(b.x, a.y)), t.x);
	float bottom = lerp(ReadWeight(uint2(a.x, b.y)), ReadWeight(b), t.x);
	return lerp(top, bottom, t.y);
}

// 最大 128 × 128 点を画面全体に配る。小さい画像は各画素を 1 度ずつ読む。
[numthreads(8, 8, 1)]
void BuildCS(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
	weights[lane] = 0;
	logSums[lane] = 0;
	if (lane == 0 && useMask > 0.5)
	{
		// 最初の同期で集計表とマスクの両方を使えるようにする。
		maskWords[0] = mask0;
		maskWords[1] = mask1;
		maskWords[2] = mask2;
		maskWords[3] = mask3;
		maskWords[4] = mask4;
		maskWords[5] = mask5;
		maskWords[6] = mask6;
		maskWords[7] = mask7;
		maskWords[8] = mask8;
	}
	GroupMemoryBarrierWithGroupSync();
	uint2 size;
	scene.GetDimensions(size.x, size.y);
	uint2 p;
	bool valid;
	if (lowFraction == 0.0 && highFraction == 1.0)
	{
		// 端を除かない測光は SceneColor.hlsl の MeasureLuminance と同じ位置で測る。
		// ボリュームの境界でマスクが白に戻るときも、細い光が測光点から外れない。
		uint2 block = (size + 15) / 16;
		uint2 offset = (id.xy % 8) * ((block + 7) / 8);
		p = group.xy * block + offset;
		valid = all(offset < block) && all(p < size);
	}
	else
	{
		uint2 grid = min(size, uint2(128, 128));
		p = ((2 * id.xy + 1) * size) / (2 * grid); // 各区画の中央。
		valid = all(id.xy < grid);
	}
	if (valid)
	{
		float4 c = scene.Load(int3(p, 0));
		float area = saturate(c.a); // 物体が描かれた割合に、画面上の位置の重みを掛ける。
		if (useMask > 0.5)
		{
			area *= MaskWeight((float2(p) + 0.5) / float2(size));
		}
		uint weight = (uint)round(area * 4096.0);
		if (weight != 0)
		{
			float luminance = dot(max(c.rgb, 0.0), float3(0.2126, 0.7152, 0.0722));
			float value = log2(clamp(luminance, 0.0001, 65504.0));
			uint bin = min(63u, (uint)((value + 14.0) * (64.0 / 30.0)));
			// 最大でも 64 点 × 16 段 × 4096 × 256。符号付き 32 ビットに収まる。
			InterlockedAdd(weights[bin], weight);
			InterlockedAdd(logSums[bin], (int)round(value * weight * 256.0));
		}
	}
	GroupMemoryBarrierWithGroupSync();
	partials[(group.y * 16 + group.x) * 64 + lane] = float2(logSums[lane] / 256.0, weights[lane]);
}

// 各スレッドが同じ明るさの列を集計する。境界にかかった区間は重なる部分だけを残す。
[numthreads(64, 1, 1)]
void ReduceCS(uint lane : SV_GroupIndex)
{
	float2 sum = 0;
	[loop]
	for (uint group = 0; group < 256; ++group)
	{
		sum += partials[group * 64 + lane];
	}
	distribution[lane] = sum;
	GroupMemoryBarrierWithGroupSync();
	if (lane == 0)
	{
		float total = 0;
		[loop]
		for (uint bin = 0; bin < 64; ++bin)
		{
			total += distribution[bin].y;
		}
		float start = total * lowFraction;
		float end = total * highFraction;
		float cumulative = 0;
		float2 accepted = 0;
		[loop]
		for (uint i = 0; i < 64; ++i)
		{
			float2 bucket = distribution[i];
			float next = cumulative + bucket.y;
			float overlap = max(0.0, min(next, end) - max(cumulative, start));
			// 区間の中心値で代用せず、実際に測った輝度の平均を使う。
			accepted += bucket * (overlap / max(1.0, bucket.y));
			cumulative = next;
		}
		measured[uint2(0, 0)] = accepted.y > 0.0 ? float2(accepted.x / accepted.y, 1.0) : float2(0.0, 0.0);
	}
}
