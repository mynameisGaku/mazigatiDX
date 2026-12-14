// SPDX-License-Identifier: MIT
// The 3D part of the standard look (Docs/R7_COLOR_SPACE.md). A full-screen triangle (no vertex buffer).
//   PromotePS: copies the target (read through an sRGB view, so the hardware turns it into linear light) into the HDR target. Alpha 0 = the 3D has not touched the pixel.
//   ResolvePS: writes the HDR target back: lerp( linear color, tone-mapped color x exposure, touched share ), encoded as sRGB. Untouched pixels come back unchanged.
//   BloomBrightPS / BloomDownPS / BloomUpPS: the bloom (Docs/R7_COLOR_SPACE.md). The light of the 3D above the threshold (after the exposure) goes into a half size target,
//              is made smaller 4 times (2 x 2 average), and each level gets the level below it added back (a tent, additive blending). ResolvePS adds level 0 to the light.
//   MeasurePS / ReducePS / AdaptPS: the automatic exposure. The log luminance of the pixels the 3D touched (weighted by the touched share) is summed into 16 x 16 blocks,
//              then into one pixel; AdaptPS moves the exposure (a 1 x 1 texture, t2) towards key / geometric mean, in steps of log2.
//              The alpha of the target is the touched share laid over the alpha before the 3D (touched + before * (1 - touched), as 2D alpha blending does).
Texture2D source : register(t0);
Texture2D before : register(t1);
Texture2D exposureTexture : register(t2); // the automatic exposure (1 x 1)
Texture2D bloomTexture : register(t3);    // level 0 of the bloom (half size)
// resolveParams: x = the fixed exposure (with the automatic exposure: the compensation on top of it), y = 1 for the automatic exposure (multiply by t2),
//                z = 1 when there is no exposure yet (go to the target at once), w = how much of the way to the target this frame goes (in log2)
// adaptParams:   x = the key (the linear brightness the geometric mean goes to), y = the smallest automatic multiplier, z = the largest
// bloomParams:   x = the bloom intensity (0 = no bloom), y = the threshold, zw = the size of the target of the pass
cbuffer cbResolve : register(b0) { float4 resolveParams; float4 adaptParams; float4 bloomParams; };

struct FullScreen { float4 position : SV_POSITION; };

FullScreen VS(uint id : SV_VertexID)
{
	FullScreen o;
	float2 corner = float2((id << 1) & 2, id & 2);
	o.position = float4(corner * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
	return o;
}

float4 PromotePS(FullScreen i) : SV_Target
{
	float4 c = source.Load(int3(i.position.xy, 0));
	return float4(c.rgb, 0.0);
}

// The shoulder of the Khronos PBR Neutral tone mapper (2024): the identity up to 0.76, then a smooth roll-off towards 1 that keeps the hue
// (value and slope are continuous at 0.76). The toe of PBR Neutral (it lowers every color by up to 0.04 to cancel the 4% specular of PBR materials) is left out:
// the colors here are the framework's own colors, not PBR shading.
float3 NeutralShoulder(float3 color)
{
	const float startCompression = 0.76;
	const float desaturation = 0.15;
	float peak = max(color.r, max(color.g, color.b));
	if (peak < startCompression)
	{
		return color;
	}
	float d = 1.0 - startCompression;
	float newPeak = 1.0 - d * d / (peak + d - startCompression);
	color *= newPeak / peak;
	float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
	return lerp(color, newPeak, g);
}

float3 LinearToSrgb(float3 c)
{
	c = saturate(c);
	return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
}

// 明示的な HDR 描画先を ShaderRect から表示用の色へ変換する。
SamplerState hdrDisplaySampler : register(s0);
cbuffer cbHdrDisplay : register(b4) { float4 hdrDisplayParams; }; // 表示時は x = 露出補正、y = 彩度、z = bloom 強度、w = 自動露出の有無。

struct HdrDisplayInput
{
	float4 position : SV_POSITION;
	float4 color : COLOR0;
	float2 uv : TEXCOORD0;
};

// 自動露出と EV 補正の積。固定露出時は履歴の画像を参照しない。
float GetHdrExposure()
{
	if (hdrDisplayParams.w <= 0.5)
	{
		return hdrDisplayParams.x;
	}
	// 履歴の計算に失敗しても、固定の補正で表示を続ける。
	float multiplier = exposureTexture.Load(int3(0, 0, 0)).r;
	return hdrDisplayParams.x * (multiplier > 0.0 && multiplier < 1.0e30 ? multiplier : 1.0);
}

float4 HdrDisplayColor(HdrDisplayInput i, float3 glow)
{
	float4 hdr = source.Sample(hdrDisplaySampler, i.uv);
	float3 color = max(hdr.rgb, 0.0) * GetHdrExposure() + glow;
	float gray = dot(color, float3(0.2126, 0.7152, 0.0722));
	color = max(lerp(gray, color, hdrDisplayParams.y), 0.0);
	return float4(LinearToSrgb(NeutralShoulder(color)), saturate(hdr.a));
}

float4 HdrDisplayPS(HdrDisplayInput i) : SV_Target
{
	return HdrDisplayColor(i, 0.0);
}

// the multiplier on the light of the 3D: the fixed one, or (automatic exposure) the one measured, times the compensation
float GetExposure()
{
	return resolveParams.y > 0.5 ? exposureTexture.Load(int3(0, 0, 0)).r * resolveParams.x : resolveParams.x;
}

// a bilinear read with Load (the pixel centers are at (p + 0.5) / size; the edges are clamped)
float4 BilinearLoad(Texture2D image, float2 uv, uint2 size)
{
	float2 p = uv * float2(size) - 0.5;
	int2 base = int2(floor(p));
	float2 f = p - float2(base);
	int2 last = int2(size) - 1;
	int2 a = clamp(base, int2(0, 0), last);
	int2 b = clamp(base + int2(1, 1), int2(0, 0), last);
	float4 top = lerp(image.Load(int3(a.x, a.y, 0)), image.Load(int3(b.x, a.y, 0)), f.x);
	float4 bottom = lerp(image.Load(int3(a.x, b.y, 0)), image.Load(int3(b.x, b.y, 0)), f.x);
	return lerp(top, bottom, f.y);
}

// 露出を適用した bloom を、彩度とトーンマップの前に合成する。
float4 HdrDisplayBloomPS(HdrDisplayInput i) : SV_Target
{
	uint width, height;
	bloomTexture.GetDimensions(width, height);
	float3 glow = BilinearLoad(bloomTexture, i.uv, uint2(width, height)).rgb * (hdrDisplayParams.z * 0.2);
	return HdrDisplayColor(i, glow);
}

float4 ResolvePS(FullScreen i) : SV_Target
{
	float4 hdr = source.Load(int3(i.position.xy, 0));
	float alphaBefore = before.Load(int3(i.position.xy, 0)).a;
	float3 color = max(hdr.rgb, 0.0);
	float touched = saturate(hdr.a);
	float exposure = GetExposure();
	float3 glow = float3(0.0, 0.0, 0.0);
	if (bloomParams.x > 0.0)
	{
		uint bloomWidth, bloomHeight;
		bloomTexture.GetDimensions(bloomWidth, bloomHeight);
		glow = BilinearLoad(bloomTexture, i.position.xy / bloomParams.zw, uint2(bloomWidth, bloomHeight)).rgb * (bloomParams.x * 0.2); // 0.2 = 1 / the number of levels
	}
	float3 mapped = lerp(color + glow, NeutralShoulder(color * exposure + glow), touched);
	return float4(LinearToSrgb(mapped), touched + alphaBefore * (1.0 - touched));
}

float Luminance(float3 c)
{
	return dot(c, float3(0.2126, 0.7152, 0.0722));
}

// one block of the HDR target (16 x 16 blocks, up to 8 x 8 samples each): x = the sum of log2 luminance x touched, y = the sum of touched
float4 MeasureLuminance(float2 position, bool bWeightByAlpha)
{
	uint width, height;
	source.GetDimensions(width, height);
	uint2 block = uint2((width + 15) / 16, (height + 15) / 16);
	uint2 stride = max(uint2(1, 1), (block + 7) / 8);
	uint2 origin = uint2(position) * block;
	float sum = 0.0;
	float weight = 0.0;
	for (uint y = 0; y < 8; ++y)
	{
		for (uint x = 0; x < 8; ++x)
		{
			uint2 offset = uint2(x, y) * stride;
			uint2 p = origin + offset;
			if (offset.x < block.x && offset.y < block.y && p.x < width && p.y < height)
			{
				float4 c = source.Load(int3(p, 0));
				float touched = bWeightByAlpha ? saturate(c.a) : 1.0;
				sum += log2(max(Luminance(max(c.rgb, 0.0)), 1.0e-4)) * touched;
				weight += touched;
			}
		}
	}
	return float4(sum, weight, 0.0, 0.0);
}

float2 ReduceLuminance()
{
	float2 total = float2(0.0, 0.0);
	for (int y = 0; y < 16; ++y)
	{
		for (int x = 0; x < 16; ++x)
		{
			total += source.Load(int3(x, y, 0)).rg;
		}
	}
	return total;
}

// 明るい場所では露出倍率を下げる。目標までの残り段数が小さくなったら、速度を保ったまま指数減衰へつなぐ。
float ApproachExposure(float previous, float target, float rate, float4 motion)
{
	float delta = log2(target) - log2(previous);
	float speed = delta < 0.0 ? motion.z : motion.w;
	if (speed < 0.0)
	{
		return exp2(lerp(log2(previous), log2(target), rate)); // 方向を指定していないときは従来の共通速度。
	}
	float travel = speed * motion.y; // このフレームで一定速度のまま進める段数。
	if (travel <= 0.0 || delta == 0.0)
	{
		return previous;
	}
	float distanceEv = abs(delta);
	float linearEv = max(0.0, distanceEv - motion.x);
	// 1 フレームの途中で切り替え点を通過する場合、残り時間だけを指数減衰に使う。
	float remaining = travel <= linearEv ? distanceEv - travel : min(distanceEv, motion.x) * exp(-(travel - linearEv) / motion.x);
	return exp2(log2(target) - sign(delta) * remaining);
}

float4 AdaptLuminance(float2 measured, float previous, bool bReset, float rate, float3 settings, float4 motion)
{
	bool bFresh = bReset || !(previous > 0.0) || !(previous < 1.0e30);
	if (measured.y < 1.0e-3)
	{
		// 測光できない間も範囲の変更は反映し、次のフレームに範囲外の履歴を渡さない。
		return float4(clamp(bFresh ? 1.0 : previous, settings.y, settings.z), 0.0, 0.0, 0.0);
	}
	float average = exp2(measured.x / measured.y);
	float target = clamp(settings.x / average, settings.y, settings.z);
	float adapted = bFresh ? target : ApproachExposure(previous, target, rate, motion);
	// 領域の移動で許容範囲が狭まったら、順応中でも新しい上下限を守る。
	return float4(clamp(adapted, settings.y, settings.z), 0.0, 0.0, 0.0);
}

float4 MeasurePS(FullScreen i) : SV_Target
{
	return MeasureLuminance(i.position.xy, true);
}

float4 ReducePS(FullScreen i) : SV_Target
{
	return float4(ReduceLuminance(), 0.0, 0.0);
}

float4 AdaptPS(FullScreen i) : SV_Target
{
	return AdaptLuminance(source.Load(int3(0, 0, 0)).rg, exposureTexture.Load(int3(0, 0, 0)).r, resolveParams.z > 0.5, resolveParams.w, adaptParams.xyz, float4(resolveParams.xy, bloomParams.xy));
}

// HDR の画像全体を測る。A は通常の透明度で、区間の描画範囲ではない。
float4 HdrExposureMeasurePS(HdrDisplayInput i) : SV_Target
{
	return MeasureLuminance(i.position.xy, false);
}

// b4 は順に目標輝度、最小倍率、最大倍率、近づく割合。負の割合で履歴をリセットする。
float4 HdrExposureAdaptPS(HdrDisplayInput i) : SV_Target
{
	bool bReset = hdrDisplayParams.w < 0.0;
	float previous = bReset ? 1.0 : exposureTexture.Load(int3(0, 0, 0)).r;
	return AdaptLuminance(ReduceLuminance(), previous, bReset, max(0.0, hdrDisplayParams.w), hdrDisplayParams.xyz, float4(1.5, 0.0, -1.0, -1.0));
}

// 書き込んだ倍率を、次のフレームが読む 1 画素へ保存する。
float4 HdrExposureHistoryPS(HdrDisplayInput i) : SV_Target
{
	return source.Load(int3(0, 0, 0));
}

// level 0 of the bloom: 2 x 2 texels of the HDR target; the light above the threshold (after the exposure) x the touched share
float4 ExtractBloom(float2 position, float exposure, float threshold, bool bWeightByAlpha)
{
	uint width, height;
	source.GetDimensions(width, height);
	int2 origin = int2(position) * 2;
	int2 last = int2(width, height) - 1;
	float3 sum = float3(0.0, 0.0, 0.0);
	for (int y = 0; y < 2; ++y)
	{
		for (int x = 0; x < 2; ++x)
		{
			float4 c = source.Load(int3(min(origin + int2(x, y), last), 0));
			sum += max(max(c.rgb, 0.0) * exposure - threshold, 0.0) * (bWeightByAlpha ? saturate(c.a) : 1.0);
		}
	}
	return float4(sum * 0.25, 0.0);
}

// the next level: the 2 x 2 average
float4 DownsampleBloom(float2 position)
{
	uint width, height;
	source.GetDimensions(width, height);
	int2 origin = int2(position) * 2;
	int2 last = int2(width, height) - 1;
	float3 sum = float3(0.0, 0.0, 0.0);
	for (int y = 0; y < 2; ++y)
	{
		for (int x = 0; x < 2; ++x)
		{
			sum += source.Load(int3(min(origin + int2(x, y), last), 0)).rgb;
		}
	}
	return float4(sum * 0.25, 0.0);
}

// the level above: the level below it (the source) read with 4 bilinear taps (a tent). The result is added to the target (additive blending)
float4 UpsampleBloom(float2 uv)
{
	uint width, height;
	source.GetDimensions(width, height);

	float2 o = 0.5 / float2(width, height);
	float4 sum = BilinearLoad(source, uv + float2(-o.x, -o.y), uint2(width, height)) + BilinearLoad(source, uv + float2(o.x, -o.y), uint2(width, height))
		+ BilinearLoad(source, uv + float2(-o.x, o.y), uint2(width, height)) + BilinearLoad(source, uv + float2(o.x, o.y), uint2(width, height));
	return float4(sum.rgb * 0.25, 0.0);
}

float4 BloomBrightPS(FullScreen i) : SV_Target
{
	return ExtractBloom(i.position.xy, GetExposure(), bloomParams.y, true);
}

float4 BloomDownPS(FullScreen i) : SV_Target
{
	return DownsampleBloom(i.position.xy);
}

float4 BloomUpPS(FullScreen i) : SV_Target
{
	return UpsampleBloom(i.position.xy / bloomParams.zw);
}

// 明示的な HDR 画像の A は透明度で、3D が触れた割合を示すマスクではない。
float4 HdrBloomBrightPS(HdrDisplayInput i) : SV_Target
{
	// 5 段の加算後も半精度の上限（65504）を超えないよう、最初に各成分を抑える。
	return min(ExtractBloom(i.position.xy, GetHdrExposure(), hdrDisplayParams.y, false), 13000.0);
}

float4 HdrBloomDownPS(HdrDisplayInput i) : SV_Target
{
	return DownsampleBloom(i.position.xy);
}

float4 HdrBloomUpPS(HdrDisplayInput i) : SV_Target
{
	return UpsampleBloom(i.uv);
}
