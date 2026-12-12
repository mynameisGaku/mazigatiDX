// SPDX-License-Identifier: MIT

cbuffer cbObject : register( b0 )
{
	row_major float4x4 g_Clip;
	row_major float4x4 g_World;
	row_major float4x4 g_NormalMatrix;
	float4 g_Params; // x = 光の計算、y = 不透明度、z = 画素照明、w = 画像あり
	float4 g_UvScaleCenter;
	float4 g_UvTranslationRotation;
	float4 g_FogDepth;
	float4 g_DistanceFog;
	float4 g_DistanceFogColor;
	float4 g_HeightFog;
	float4 g_HeightFogColor;
	row_major float4x4 g_LightViewProjection;
	float4 g_ShadowParams; // x = 影の絵の幅、y = 高さ、z = 補正の深さ、w = 影を受けるスロットの印（0 なら、影を受けない）
};
// 個体番号で、その個体に渡された行列を選ぶ。CPU で組み立てたクリップ行列を、そのまま使う。
#ifdef MAX_FORWARD_INSTANCES
struct ForwardInstance
{
	row_major float4x4 Clip;
	row_major float4x4 World;
	row_major float4x4 Normal;
};
cbuffer cbInstances : register( b7 )
{
	ForwardInstance g_Instances[MAX_FORWARD_INSTANCES];
};
#endif
// 光の定数（cbLight、b6）と光の式（LightSum）は、前に置く LightModel.hlsli にある。
#ifdef SKINNED
// GPU スキニング。骨の行列（3 つの float4 = 行列の 1〜3 列。v * M の行ベクトルの規約）。MAX_SKIN_BONES 個ぶん（32 の倍数。32〜256。描画ごとに転送する量を、使う骨の数に合わせて小さくするため、段階ごとに別のシェーダーにする）。
#ifndef MAX_SKIN_BONES
#define MAX_SKIN_BONES 256
#endif
cbuffer cbBones : register( b1 )
{
	float4 g_Bones[3 * MAX_SKIN_BONES];
};
// 頂点ごとの骨と重み（FStaticModelSkinVertex と同じ 24 バイト。骨の番号は 16 ビットを 2 つずつ）。重みの合計は 1。
struct SkinVertex { uint Bones01; uint Bones23; float4 Weights; };
StructuredBuffer<SkinVertex> g_Skin : register( t2 );
// 骨の変形の前の位置と法線を、骨と重みで変形する（NModelRig::Deform と同じ式）。
void SkinVertexData( uint id, inout float3 position, inout float3 normal )
{
	SkinVertex skin = g_Skin[id];
	uint4 bones = uint4( skin.Bones01 & 0xFFFFu, skin.Bones01 >> 16, skin.Bones23 & 0xFFFFu, skin.Bones23 >> 16 );
	float4 p = float4( position, 1.0 );
	float3 skinnedPosition = float3( 0.0, 0.0, 0.0 );
	float3 skinnedNormal = float3( 0.0, 0.0, 0.0 );
	[unroll] for ( int k = 0; k < 4; ++k )
	{
		float weight = skin.Weights[k];
		uint b = bones[k] * 3;
		float4 c0 = g_Bones[b];
		float4 c1 = g_Bones[b + 1];
		float4 c2 = g_Bones[b + 2];
		skinnedPosition += float3( dot( p, c0 ), dot( p, c1 ), dot( p, c2 ) ) * weight;
		skinnedNormal += float3( dot( normal, c0.xyz ), dot( normal, c1.xyz ), dot( normal, c2.xyz ) ) * weight;
	}
	position = skinnedPosition;
	normal = skinnedNormal;
}
#endif
Texture2D g_Base : register( t0 );
Texture2D g_ShadowMap : register( t1 );
SamplerState g_Sampler : register( s0 );
struct VI { float3 Position : POSITION; float3 Normal : NORMAL; float4 Diffuse : COLOR0; float4 Specular : COLOR1; float2 Uv : TEXCOORD0; };
struct VO { float4 Position : SV_POSITION; float4 Color : COLOR0; float2 Uv : TEXCOORD0; float3 World : TEXCOORD1; float3 Normal : TEXCOORD2; float3 Specular : COLOR1; float4 Fog : TEXCOORD3; float3 Shadowed : TEXCOORD4; float3 LightPos : TEXCOORD5; };
// 影を受けるライト（印が g_ShadowParams.w と重なる）の分は、shadowed へ。それ以外（と、環境光・自己発光）は、戻り値へ。
float3 ForwardLightSplit( float3 world, float3 n, float3 vertexDiffuse, float3 vertexSpecular, out float3 shadowed )
{
	return LightSum( world, n, vertexDiffuse, vertexSpecular, int( g_ShadowParams.w ), shadowed );
}
float3 ForwardLight( float3 world, float3 n, float3 vertexDiffuse, float3 vertexSpecular )
{
	float3 shadowed;
	return ForwardLightSplit( world, n, vertexDiffuse, vertexSpecular, shadowed );
}
// 影の絵と比べて、光が届く割合（3x3 の平均）。BuiltIn.hlsl の ShadowFactor と同じ。
float ShadowFactor( float3 p )
{
	if ( p.z < 0.0 || p.z > 1.0 || abs( p.x ) > 1.0 || abs( p.y ) > 1.0 )
	{
		return 1.0;
	}
	float2 size = g_ShadowParams.xy;
	float2 texel = float2( p.x * 0.5 + 0.5, 0.5 - p.y * 0.5 ) * size;
	int2 center = int2( floor( texel ) );
	int2 last = int2( size ) - 1;
	float lit = 0.0;
	for ( int y = -1; y <= 1; ++y )
	{
		for ( int x = -1; x <= 1; ++x )
		{
			int2 t = clamp( center + int2( x, y ), int2( 0, 0 ), last );
			float stored = g_ShadowMap.Load( int3( t, 0 ) ).r;
			lit += ( p.z - g_ShadowParams.z <= stored ) ? 1.0 : 0.0;
		}
	}
	return lit / 9.0;
}
// フォグに隠れない割合を、0..1 に丸めずに返す（頂点で計算して補間し、ピクセルシェーダーで 0..1 に丸める。DxLib と同じ。大きな多角形でも、画素ごとの式と同じになる）。
// 距離は、カメラの後ろ（負）も、そのまま使う。高さは、Start より下だけ。
float FogFactor( float4 settings, float value, bool height )
{
	int mode = int( settings.w );
	float depth = height ? max( 0.0, settings.x - value ) : value;
	float factor = 1.0;
	if ( mode == 1 )
	{
		factor = exp( min( -settings.z * depth, 80.0 ) );
	}
	else if ( mode == 2 )
	{
		float d = settings.z * depth;
		factor = exp( -d * d );
	}
	else if ( mode == 3 )
	{
		if ( height )
		{
			factor = 1.0 - ( settings.y != settings.x ? ( value - settings.x ) / ( settings.y - settings.x ) : ( value < settings.y ? 1.0 : 0.0 ) );
		}
		else
		{
			factor = settings.y > settings.x ? ( settings.y - depth ) / ( settings.y - settings.x ) : ( depth < settings.y ? 1.0 : 0.0 );
		}
	}
	return isfinite( factor ) ? factor : 1.0;
}
// 補間した係数（x = 距離、y = 高さ）を、画素ごとに 0..1 へ丸めて、フォグの色へ混ぜる（距離 → 高さの順。区間の版は、線形の光で混ぜる）。
float3 ApplyFog( float3 color, float2 factors )
{
	if ( g_DistanceFog.w != 0.0 )
	{
		color = lerp( LIGHT_COLOR( g_DistanceFogColor.rgb ), color, saturate( factors.x ) );
	}
	if ( g_HeightFog.w != 0.0 )
	{
		color = lerp( LIGHT_COLOR( g_HeightFogColor.rgb ), color, saturate( factors.y ) );
	}
	return color;
}
float3 RoundFogColor( float3 value ) { return floor( saturate( value ) * 255.0 + 0.5 ) / 255.0; }
#ifdef SKINNED
VO ForwardVS( VI i, uint vertexId : SV_VertexID )
#elif defined( MAX_FORWARD_INSTANCES )
VO ForwardVS( VI i, uint instanceId : SV_InstanceID )
#else
VO ForwardVS( VI i )
#endif
{
	VO o;
	float3 modelPosition = i.Position;
	float3 modelNormal = i.Normal;
#ifdef SKINNED
	SkinVertexData( vertexId, modelPosition, modelNormal );
#endif
	float4 local = float4( modelPosition, 1.0 );
#ifdef MAX_FORWARD_INSTANCES
	const ForwardInstance instance = g_Instances[instanceId]; // この頂点が属する個体の変換。
	o.Position = mul( local, instance.Clip );
	o.World = mul( local, instance.World ).xyz;
	float3 normal = mul( float4( modelNormal, 0.0 ), instance.Normal ).xyz;
#else
	o.Position = mul( local, g_Clip );
	o.World = mul( local, g_World ).xyz;
	float3 normal = mul( float4( modelNormal, 0.0 ), g_NormalMatrix ).xyz;
#endif
	float normalLength = length( normal );
	o.Normal = normalLength > 1.0e-4 ? normal / normalLength : float3( 0.0, 1.0, 0.0 );
	// 頂点の色は、この版の色にして渡す（区間の版では、線形の光。光の計算も、線形の光で行う）。
	o.Specular = LIGHT_COLOR( i.Specular.rgb );
	float3 color;
	float3 shadowed = float3( 0.0, 0.0, 0.0 );
	if ( g_Params.z > 0.5 )
	{
		color = LIGHT_COLOR( i.Diffuse.rgb );
	}
	else if ( g_Params.x > 0.5 )
	{
		color = ForwardLightSplit( o.World, o.Normal, LIGHT_COLOR( i.Diffuse.rgb ), LIGHT_COLOR( i.Specular.rgb ), shadowed );
	}
	else
	{
		color = LIGHT_COLOR( saturate( i.Diffuse.rgb + i.Specular.rgb ) ) * LIGHT_COLOR( g_LightBright.rgb );
	}
	o.Fog = float4( 1.0, 1.0, 0.0, 0.0 ); // x = 距離の係数、y = 高さの係数（丸めない値。ピクセルシェーダーで、補間してから 0..1 に丸めて混ぜる）。
	if ( g_DistanceFog.w != 0.0 || g_HeightFog.w != 0.0 )
	{
#if !defined( SCENE_LINEAR_OUTPUT )
		color = RoundFogColor( color ); // DxLib と同じく、フォグを混ぜる前の色を 8 ビットに丸める（区間の版は、丸めない）
#endif
		if ( g_DistanceFog.w != 0.0 )
		{
			o.Fog.x = FogFactor( g_DistanceFog, dot( float4( o.World, 1.0 ), g_FogDepth ), false );
		}
		if ( g_HeightFog.w != 0.0 )
		{
			o.Fog.y = FogFactor( g_HeightFog, o.World.y, true );
		}
	}
	o.Color = float4( color, i.Diffuse.a * g_Params.y );
	o.Shadowed = shadowed;
	o.LightPos = g_ShadowParams.w > 0.5 ? mul( float4( o.World, 1.0 ), g_LightViewProjection ).xyz : float3( 0.0, 0.0, 0.0 );
	float2 centered = ( i.Uv - g_UvScaleCenter.zw ) * g_UvScaleCenter.xy;
	o.Uv = float2( centered.x * g_UvTranslationRotation.w - centered.y * g_UvTranslationRotation.z, centered.x * g_UvTranslationRotation.z + centered.y * g_UvTranslationRotation.w ) + g_UvScaleCenter.zw + g_UvTranslationRotation.xy;
	return o;
}
float4 ForwardColor( VO i )
{
	return g_Params.z > 0.5 ? float4( ForwardLight( i.World, normalize( i.Normal ), i.Color.rgb, i.Specular ), i.Color.a ) : i.Color;
}
float4 ForwardPS( VO i ) : SV_Target
{
	float4 c = ForwardColor( i );
	c.rgb = ApplyFog( c.rgb, i.Fog.xy );
	return c;
}
float4 ForwardTexturedPS( VO i ) : SV_Target
{
	float4 c = ForwardColor( i ) * LightTexel( g_Base.Sample( g_Sampler, i.Uv ) );
	if ( c.a <= 0.0 )
	{
		discard;
	}
	c.rgb = ApplyFog( c.rgb, i.Fog.xy );
	return c;
}
float4 ForwardShadowColor( VO i ) { float s = ShadowFactor( i.LightPos ); return float4( i.Color.rgb + i.Shadowed * s, i.Color.a ); }
float4 ForwardShadowPS( VO i ) : SV_Target
{
	float4 c = ForwardShadowColor( i );
	if ( c.a <= 0.0 )
	{
		discard;
	}
	return c;
}
float4 ForwardShadowTexturedPS( VO i ) : SV_Target
{
	float4 c = ForwardShadowColor( i ) * LightTexel( g_Base.Sample( g_Sampler, i.Uv ) );
	if ( c.a <= 0.0 )
	{
		discard;
	}
	return c;
}
// 影の絵へ、光から見た深度だけを書く（BuiltIn.hlsl の ShadowDepthMain と同じ）。b0 の g_Clip だけを使う。
struct DepthVO { float4 Position : SV_POSITION; };
#ifdef SKINNED
DepthVO ForwardDepthVS( VI i, uint vertexId : SV_VertexID )
{
	float3 modelPosition = i.Position;
	float3 modelNormal = i.Normal;
	SkinVertexData( vertexId, modelPosition, modelNormal );
	DepthVO o;
	o.Position = mul( float4( modelPosition, 1.0 ), g_Clip );
	return o;
}
#else
DepthVO ForwardDepthVS( VI i ) { DepthVO o; o.Position = mul( float4( i.Position, 1.0 ), g_Clip ); return o; }
#endif
float4 ForwardDepthPS( DepthVO i ) : SV_Target { return float4( i.Position.z, 0.0, 0.0, 1.0 ); }

// 標準見た目の 3D の区間の版（SCENE_LINEAR_OUTPUT）は、同じ入り口（ForwardVS と 4 つのピクセルシェーダー）を、その定義つきでコンパイルしたもの。
// 頂点シェーダーも区間の版を使い、光を線形の光で計算して、0..1 に丸めない値を渡す（影を受ける光と受けない光も、丸めずに足す）。
