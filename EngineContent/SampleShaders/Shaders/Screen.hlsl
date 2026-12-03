// SPDX-License-Identifier: MIT
// 画面のコピー、白黒、周辺の暗さ、モザイク、ゆがみ。

cbuffer cbPost : register( b4 )
{
	float4 g_Parameters;
};

Texture2D g_Scene : register( t0 );
SamplerState g_Sampler : register( s0 );

struct PixelInput
{
	float4 Position : SV_POSITION;
	float4 Color : COLOR0;
	float2 Uv : TEXCOORD0;
};

float4 CopyPS( PixelInput i ) : SV_Target
{
	return g_Scene.Sample( g_Sampler, i.Uv );
}

float4 GrayscalePS( PixelInput i ) : SV_Target
{
	float3 color = g_Scene.Sample( g_Sampler, i.Uv ).rgb;
	float gray = dot( color, float3( 0.299, 0.587, 0.114 ) );
	return float4( gray, gray, gray, 1 );
}

float4 VignettePS( PixelInput i ) : SV_Target
{
	float3 color = g_Scene.Sample( g_Sampler, i.Uv ).rgb;
	float2 center = i.Uv - 0.5;
	float darkness = saturate( 1.0 - dot( center, center ) * 2.6 );
	return float4( color * darkness, 1 );
}

float4 PixelatePS( PixelInput i ) : SV_Target
{
	float2 blocks = float2( 128.0, 64.0 );
	float2 uv = ( floor( i.Uv * blocks ) + 0.5 ) / blocks;
	return g_Scene.Sample( g_Sampler, uv );
}

float4 DistortPS( PixelInput i ) : SV_Target
{
	float2 uv = i.Uv;
	uv.x += sin( uv.y * 36.0 + g_Parameters.x * 3.0 ) * 0.008;
	uv.y += sin( uv.x * 24.0 + g_Parameters.x * 2.0 ) * 0.006;
	return g_Scene.Sample( g_Sampler, uv );
}
