// SPDX-License-Identifier: MIT
// 表示用 RGB の輝度差を見て、輪郭の方向にだけ色を混ぜる。
Texture2D sceneColor : register(t0);
#ifdef FXAA_SCENE_SEGMENT
// HDR のアルファは、この区間の 3D が触れた割合。
Texture2D sceneCoverage : register(t1);
#endif
SamplerState linearClamp : register(s0);

struct FxaaInput
{
	float4 position : SV_POSITION;
	float4 color : COLOR0;
	float2 uv : TEXCOORD0;
};

// 表示用の RGB を、画面で見える明るさの目安に換える。
float FxaaLuma(float3 color)
{
	return dot(color, float3(0.299, 0.587, 0.114));
}

float4 ApplyFxaa(float2 uv, float2 texel, float4 center)
{
	float middle = FxaaLuma(center.rgb);
	float nw = FxaaLuma(sceneColor.SampleLevel(linearClamp, uv + texel * float2(-1.0, -1.0), 0).rgb);
	float ne = FxaaLuma(sceneColor.SampleLevel(linearClamp, uv + texel * float2( 1.0, -1.0), 0).rgb);
	float sw = FxaaLuma(sceneColor.SampleLevel(linearClamp, uv + texel * float2(-1.0,  1.0), 0).rgb);
	float se = FxaaLuma(sceneColor.SampleLevel(linearClamp, uv + texel * float2( 1.0,  1.0), 0).rgb);
	float low = min(middle, min(min(nw, ne), min(sw, se)));
	float high = max(middle, max(max(nw, ne), max(sw, se)));
	if (high - low < max(0.03125, high * 0.125))
	{
		return center;
	}

	// 輝度の勾配に直交する向きが輪郭。片寄りの強い場所では採る距離を抑える。
	float2 direction = float2((sw + se) - (nw + ne), (nw + sw) - (ne + se));
	float reduction = max((nw + ne + sw + se) * (1.0 / 32.0), 1.0 / 128.0);
	float divisor = min(abs(direction.x), abs(direction.y)) + reduction;
	float2 span = clamp(direction / divisor, -8.0, 8.0) * texel;

	// 輪郭を跨いで周りの明るさの範囲から外れたときは、狭い範囲の色を選ぶ。
	float3 nearColor = (sceneColor.SampleLevel(linearClamp, uv - span / 6.0, 0).rgb + sceneColor.SampleLevel(linearClamp, uv + span / 6.0, 0).rgb) * 0.5;
	float3 farColor = (sceneColor.SampleLevel(linearClamp, uv - span * 0.5, 0).rgb + sceneColor.SampleLevel(linearClamp, uv + span * 0.5, 0).rgb) * 0.25 + nearColor * 0.5;
	float farLuma = FxaaLuma(farColor);
	return float4(farLuma < low || farLuma > high ? nearColor : farColor, center.a);
}

#ifdef FXAA_SCENE_SEGMENT
// 3D が覆った画素だけを補正し、先に描かれた 2D と表示用アルファを保つ。
float4 SceneFxaaPS(float4 position : SV_POSITION) : SV_Target
{
	int3 pixel = int3(int2(position.xy), 0);
	float4 center = sceneColor.Load(pixel);
	if (sceneCoverage.Load(pixel).a <= 0.0)
	{
		return center;
	}
	uint width, height;
	sceneColor.GetDimensions(width, height);
	float2 texel = 1.0 / float2(width, height);
	return ApplyFxaa(position.xy * texel, texel, center);
}
#else
// 独立したサンプルの表示パスは、入力画像のすべての画素を補正する。
float4 FxaaPS(FxaaInput input) : SV_Target
{
	uint width, height;
	sceneColor.GetDimensions(width, height);
	float2 texel = 1.0 / float2(width, height);
	return ApplyFxaa(input.uv, texel, sceneColor.SampleLevel(linearClamp, input.uv, 0));
}
#endif
