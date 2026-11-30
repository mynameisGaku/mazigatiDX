// SPDX-License-Identifier: MIT
// The 3D part of the standard look (Docs/R7_COLOR_SPACE.md). A full-screen triangle (no vertex buffer).
//   PromotePS: copies the target (read through an sRGB view, so the hardware turns it into linear light) into the HDR target. Alpha 0 = the 3D has not touched the pixel.
//   ResolvePS: writes the HDR target back: lerp( linear color, tone-mapped color x exposure, touched share ), encoded as sRGB. Untouched pixels come back unchanged.
//              The alpha of the target is the touched share laid over the alpha before the 3D (touched + before * (1 - touched), as 2D alpha blending does).
Texture2D source : register(t0);
Texture2D before : register(t1);
cbuffer cbResolve : register(b0) { float4 resolveParams; }; // x = the exposure (the multiplier on the light of the 3D before the tone map)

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
	float3 mapped = lerp(color, NeutralShoulder(color * resolveParams.x), touched);
	return float4(LinearToSrgb(mapped), touched + alphaBefore * (1.0 - touched));
}
