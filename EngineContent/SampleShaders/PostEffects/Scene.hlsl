// SPDX-License-Identifier: MIT
// 夜の広場の頂点、照明、色と深度の出力。頂点入力は FShaderVertex3D と同じ並び。

cbuffer cbScene : register( b4 )
{
	row_major float4x4 g_ViewProjection;
	float4 g_LightDirection;
	float4 g_CameraPosition;
	float4 g_Time;
	float4 g_OrbPositions[6];
	float4 g_OrbColors[6];
};

cbuffer cbObject : register( b5 )
{
	row_major float4x4 g_World;
	float4 g_Albedo;
	float4 g_Emission;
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
};

// 2 つの出力: 色（いまの描画先）と、深度（出力 1 の描画先）
struct SceneOutput
{
	float4 Color : SV_Target0;
	float4 Depth : SV_Target1;
};

// 夜の光: 空の明るさ + 月の光 + 光る玉（近いほど強い点の光）。光の裏側も真っ黒にしないよう、月の光は回り込ませる（ラップ）
float3 Lighting( float3 normal, float3 world )
{
	float3 light = float3( 0.10, 0.11, 0.17 );
	light += float3( 0.24, 0.27, 0.40 ) * saturate( ( dot( normal, -g_LightDirection.xyz ) + 0.5 ) / 1.5 );
	for ( int k = 0; k < 6; ++k )
	{
		float3 toOrb = g_OrbPositions[k].xyz - world;
		float distanceSquared = dot( toOrb, toOrb );
		light += g_OrbColors[k].rgb * saturate( dot( normal, toOrb * rsqrt( distanceSquared ) ) ) / ( 1.0 + distanceSquared * 0.12 );
	}
	return light;
}

// 色と深度をまとめる。深度は、カメラからの距離を Far で割ったもの（0〜1）
SceneOutput MakeOutput( float3 color, float3 world )
{
	SceneOutput o;
	o.Color = float4( color, 1 );
	float depth = distance( g_CameraPosition.xyz, world ) / g_Time.y;
	o.Depth = float4( depth, 0, 0, 1 );
	return o;
}

VertexOutput SceneVS( VertexInput i )
{
	VertexOutput o;
	float4 world = mul( float4( i.Position, 1 ), g_World );
	o.Position = mul( world, g_ViewProjection );
	o.Normal = mul( i.Normal, (float3x3)g_World );
	o.World = world.xyz;
	return o;
}

SceneOutput ObjectPS( VertexOutput i )
{
	float3 normal = normalize( i.Normal );
	float3 color = g_Albedo.rgb * Lighting( normal, i.World ) + g_Emission.rgb;
	return MakeOutput( color, i.World );
}

SceneOutput GroundPS( VertexOutput i )
{
	float2 cell = i.World.xz / 4.0;
	float2 edge = abs( frac( cell ) - 0.5 );
	float groove = smoothstep( 0.47, 0.495, max( edge.x, edge.y ) );
	float pulse = 0.6 + 0.4 * sin( length( i.World.xz ) * 0.5 - g_Time.x * 2.0 );
	float3 albedo = float3( 0.30, 0.31, 0.36 ) * ( 0.85 + 0.15 * frac( sin( dot( floor( cell ), float2( 12.9898, 78.233 ) ) ) * 43758.5453 ) );
	float3 glow = float3( 0.2, 1.2, 2.4 ) * groove * pulse;
	float fade = saturate( 1.3 - length( i.World.xz ) / 36.0 );
	float3 color = albedo * Lighting( float3( 0, 1, 0 ), i.World ) + glow * fade;
	return MakeOutput( color, i.World );
}
