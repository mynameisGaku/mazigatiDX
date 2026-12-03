// SPDX-License-Identifier: MIT
// 広場の明部を抽出し、ぼかしてから深度フォグと合成する。

cbuffer cbPost : register( b4 )
{
	float4 g_Parameters;
	float4 g_Sampling;
	float4 g_Modes;
	float4 g_FogColor;
};

Texture2D g_Texture0 : register( t0 );
Texture2D g_Texture1 : register( t1 );
Texture2D g_Texture2 : register( t2 );
SamplerState g_Sampler : register( s0 );

struct PixelInput
{
	float4 Position : SV_POSITION;
	float4 Color : COLOR0;
	float2 Uv : TEXCOORD0;
};

float4 BloomExtractPS( PixelInput i ) : SV_Target
{
	float2 offset = g_Sampling.xy * 0.5;
	float3 color = g_Texture0.Sample( g_Sampler, i.Uv + float2( -offset.x, -offset.y ) ).rgb;
	color += g_Texture0.Sample( g_Sampler, i.Uv + float2( offset.x, -offset.y ) ).rgb;
	color += g_Texture0.Sample( g_Sampler, i.Uv + float2( -offset.x, offset.y ) ).rgb;
	color += g_Texture0.Sample( g_Sampler, i.Uv + float2( offset.x, offset.y ) ).rgb;
	color *= 0.25 * g_Parameters.x;
	float brightness = max( color.r, max( color.g, color.b ) );
	float threshold = g_Parameters.y;
	float knee = threshold * 0.5;
	float soft = clamp( brightness - threshold + knee, 0.0, 2.0 * knee );
	soft = soft * soft / ( 4.0 * knee + 1e-4 );
	float contribution = max( soft, brightness - threshold ) / max( brightness, 1e-4 );
	return float4( color * contribution, 1 );
}

float4 BloomBlurPS( PixelInput i ) : SV_Target
{
	const float weights[5] = { 0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216 };
	float2 step = g_Sampling.xy * g_Sampling.zw;
	float3 color = g_Texture0.Sample( g_Sampler, i.Uv ).rgb * weights[0];
	for ( int k = 1; k < 5; ++k )
	{
		color += g_Texture0.Sample( g_Sampler, i.Uv + step * k ).rgb * weights[k];
		color += g_Texture0.Sample( g_Sampler, i.Uv - step * k ).rgb * weights[k];
	}
	return float4( color, 1 );
}

float3 ToneMapAces( float3 x )
{
	return saturate( ( x * ( 2.51 * x + 0.03 ) ) / ( x * ( 2.43 * x + 0.59 ) + 0.14 ) );
}

float3 ToneMapReinhard( float3 x )
{
	return x / ( 1.0 + x );
}

float4 CompositePS( PixelInput i ) : SV_Target
{
	float3 scene = g_Texture0.Sample( g_Sampler, i.Uv ).rgb;
	float3 bloom = g_Texture1.Sample( g_Sampler, i.Uv ).rgb;
	float depth = g_Texture2.Sample( g_Sampler, i.Uv ).r;
	float exposure = g_Parameters.x;
	int mode = (int)g_Modes.x;

	// 深度: 近いほど白い
	if ( mode == 3 )
	{
		float value = 1.0 - saturate( depth * 2.5 );
		return float4( value, value, value, 1 );
	}
	// ブルームだけ
	if ( mode == 2 )
	{
		return float4( ToneMapAces( bloom * g_Parameters.z * exposure ), 1 );
	}
	// 8 ビット相当: 露出を掛けて、1 で切るだけ（ブルームも霧もトーンマップもない）
	if ( mode == 1 )
	{
		return float4( saturate( scene * exposure ), 1 );
	}

	float3 color = scene;
	if ( g_Modes.z > 0.5 )
	{
		color += bloom * g_Parameters.z;
	}
	if ( g_Modes.w > 0.5 )
	{
		float distanceToCamera = depth * g_FogColor.w;
		float fog = 1.0 - exp( -distanceToCamera * g_Parameters.w );
		color = lerp( color, g_FogColor.rgb, saturate( fog ) );
	}
	color *= exposure;
	int toneMap = (int)g_Modes.y;
	if ( toneMap == 0 )
	{
		color = ToneMapAces( color );
	}
	else if ( toneMap == 1 )
	{
		color = ToneMapReinhard( color );
	}
	return float4( saturate( color ), 1 );
}
