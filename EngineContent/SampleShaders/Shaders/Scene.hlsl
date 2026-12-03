// SPDX-License-Identifier: MIT
// 頂点入力は FShaderVertex3D と同じ並び。物体と地面は同じ頂点シェーダーを使う。

cbuffer cbScene : register( b4 )
{
	row_major float4x4 g_ViewProjection;
	float4 g_LightDirection;
	float4 g_CameraPosition;
	float4 g_Time;
};

cbuffer cbObject : register( b5 )
{
	row_major float4x4 g_World;
	float4 g_Color;
	float4 g_Options;
};

struct VertexInput
{
	float3 Position : POSITION;
	float4 SubPosition : POSITION1;
	float3 Normal : NORMAL;
	float3 Tangent : TANGENT;
	float3 Binormal : BINORMAL;
	float4 Diffuse : COLOR0;
	float4 Specular : COLOR1;
	float2 Uv : TEXCOORD0;
	float2 SubUv : TEXCOORD1;
};

struct VertexOutput
{
	float4 Position : SV_POSITION;
	float3 Normal : TEXCOORD0;
	float3 World : TEXCOORD1;
	float2 Uv : TEXCOORD2;
};

VertexOutput SceneVS( VertexInput i )
{
	VertexOutput o;
	float4 world = mul( float4( i.Position, 1 ), g_World );
	world.y += sin( world.x * 1.5 + world.z * 1.1 + g_Time.x * 3.0 ) * g_Options.x;
	o.Position = mul( world, g_ViewProjection );
	o.Normal = mul( i.Normal, (float3x3)g_World );
	o.World = world.xyz;
	o.Uv = i.Uv;
	return o;
}

float4 ToonPS( VertexOutput i ) : SV_Target
{
	float3 normal = normalize( i.Normal );
	float lighting = dot( normal, -normalize( g_LightDirection.xyz ) );
	float band = lighting > 0.55 ? 1.0 : ( lighting > 0.1 ? 0.62 : 0.32 );
	float3 toCamera = normalize( g_CameraPosition.xyz - i.World );
	float rim = pow( 1.0 - saturate( dot( normal, toCamera ) ), 3.0 );
	return float4( g_Color.rgb * band + rim * 0.4, 1 );
}

float4 NormalPS( VertexOutput i ) : SV_Target
{
	return float4( normalize( i.Normal ) * 0.5 + 0.5, 1 );
}

float4 DepthPS( VertexOutput i ) : SV_Target
{
	float nearZ = g_Time.y;
	float farZ = g_Time.z;
	float distance = nearZ * farZ / ( farZ - i.Position.z * ( farZ - nearZ ) );
	float value = saturate( 1.0 - distance / 70.0 );
	return float4( value, value, value, 1 );
}

float4 RipplePS( VertexOutput i ) : SV_Target
{
	float distance = length( i.World.xz );
	float wave = sin( distance * 2.4 - g_Time.x * 3.0 ) * 0.5 + 0.5;
	float3 color = lerp( float3( 0.08, 0.22, 0.42 ), float3( 0.28, 0.62, 0.82 ), wave );
	float fade = saturate( 1.25 - distance / 38.0 );
	return float4( color * fade, 1 );
}

float4 CheckerPS( VertexOutput i ) : SV_Target
{
	float parity = fmod( floor( i.World.x * 0.5 ) + floor( i.World.z * 0.5 ), 2.0 );
	float3 color = lerp( float3( 0.22, 0.24, 0.30 ), float3( 0.62, 0.64, 0.70 ), abs( parity ) );
	float fade = saturate( 1.25 - length( i.World.xz ) / 38.0 );
	return float4( color * fade, 1 );
}
