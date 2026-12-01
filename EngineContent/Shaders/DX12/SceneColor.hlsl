// SPDX-License-Identifier: MIT
// The 3D part of the standard look (Docs/R7_COLOR_SPACE.md). A full-screen triangle (no vertex buffer).
//   PromotePS: copies the target (read through an sRGB view, so the hardware turns it into linear light) into the HDR target. Alpha 0 = the 3D has not touched the pixel.
//   ResolvePS: writes the HDR target back: lerp( linear color, tone-mapped color x exposure, touched share ), encoded as sRGB. Untouched pixels come back unchanged.
//   MeasurePS / ReducePS / AdaptPS: the automatic exposure. The log luminance of the pixels the 3D touched (weighted by the touched share) is summed into 16 x 16 blocks,
//              then into one pixel; AdaptPS moves the exposure (a 1 x 1 texture, t2) towards key / geometric mean, in steps of log2.
//              The alpha of the target is the touched share laid over the alpha before the 3D (touched + before * (1 - touched), as 2D alpha blending does).
Texture2D source : register(t0);
Texture2D before : register(t1);
Texture2D exposureTexture : register(t2); // the automatic exposure (1 x 1)
// resolveParams: x = the fixed exposure (with the automatic exposure: the compensation on top of it), y = 1 for the automatic exposure (multiply by t2),
//                z = 1 when there is no exposure yet (go to the target at once), w = how much of the way to the target this frame goes (in log2)
// adaptParams:   x = the key (the linear brightness the geometric mean goes to), y = the smallest automatic multiplier, z = the largest
cbuffer cbResolve : register(b0) { float4 resolveParams; float4 adaptParams; };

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

float4 ResolvePS(FullScreen i) : SV_Target
{
	float4 hdr = source.Load(int3(i.position.xy, 0));
	float alphaBefore = before.Load(int3(i.position.xy, 0)).a;
	float3 color = max(hdr.rgb, 0.0);
	float touched = saturate(hdr.a);
	float exposure = resolveParams.y > 0.5 ? exposureTexture.Load(int3(0, 0, 0)).r * resolveParams.x : resolveParams.x;
	float3 mapped = lerp(color, NeutralShoulder(color * exposure), touched);
	return float4(LinearToSrgb(mapped), touched + alphaBefore * (1.0 - touched));
}

float Luminance(float3 c)
{
	return dot(c, float3(0.2126, 0.7152, 0.0722));
}

// one block of the HDR target (16 x 16 blocks, up to 8 x 8 samples each): x = the sum of log2 luminance x touched, y = the sum of touched
float4 MeasurePS(FullScreen i) : SV_Target
{
	uint width, height;
	source.GetDimensions(width, height);
	uint2 block = uint2((width + 15) / 16, (height + 15) / 16);
	uint2 stride = max(uint2(1, 1), (block + 7) / 8);
	uint2 origin = uint2(i.position.xy) * block;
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
				float touched = saturate(c.a);
				sum += log2(max(Luminance(max(c.rgb, 0.0)), 1.0e-4)) * touched;
				weight += touched;
			}
		}
	}
	return float4(sum, weight, 0.0, 0.0);
}

float4 ReducePS(FullScreen i) : SV_Target
{
	float2 total = float2(0.0, 0.0);
	for (int y = 0; y < 16; ++y)
	{
		for (int x = 0; x < 16; ++x)
		{
			total += source.Load(int3(x, y, 0)).rg;
		}
	}
	return float4(total, 0.0, 0.0);
}

float4 AdaptPS(FullScreen i) : SV_Target
{
	float2 measured = source.Load(int3(0, 0, 0)).rg;
	float previous = exposureTexture.Load(int3(0, 0, 0)).r;
	bool bFresh = resolveParams.z > 0.5 || !(previous > 0.0) || !(previous < 1.0e30);
	if (measured.y < 1.0e-3)
	{
		return float4(bFresh ? 1.0 : previous, 0.0, 0.0, 0.0); // the 3D touched nothing: keep the exposure
	}
	float average = exp2(measured.x / measured.y);
	float target = clamp(adaptParams.x / average, adaptParams.y, adaptParams.z);
	float adapted = bFresh ? target : exp2(lerp(log2(previous), log2(target), resolveParams.w));
	return float4(adapted, 0.0, 0.0, 0.0);
}
