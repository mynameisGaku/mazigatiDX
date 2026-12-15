// SPDX-License-Identifier: MIT

cbuffer cbScene : register( b4 )
{
	row_major float4x4 g_ViewProjection;
	float4 g_LightDirection;
	float4 g_CameraPosition;
	float4 g_Time;
	float4 g_LightColor;
	float4 g_SkyColor;
	float4 g_GroundColor;
	float4 g_AmbientColor;
	float4 g_Environment;
	float4 g_PointLightPositions[4];
	float4 g_PointLightColors[4];
	row_major float4x4 g_ShadowViewProjection;
	float4 g_ShadowOptions;
	float4 g_CameraForward;   // xyz = the direction the camera faces (unit), w = 1 for an orthographic camera
	float4 g_OpaqueDepth;     // x は不透明深度の有無、yz は縮尺、w の下位二ビットは手前・奥のガラスの有無。
	float4 g_ReflectionOrigin; // xyz は六面の撮影位置、w が 1 なら透過光を除いたガラスの反射を記録する。
	float4 g_WaterDepthRange; // xy は現在のガラス群が受け持つ水の前方距離 / Far。
};

cbuffer cbObject : register( b5 )
{
	row_major float4x4 g_World;
	float4 g_Color;
	float4 g_Options; // y はモデルの不透明度、z が 1 なら一枚の板ガラス。
};

SamplerState g_Sampler : register( s0 );

// The depth of a point: its distance from the camera along the camera's forward axis (world units).
// It is computed from the world position (interpolated with perspective correction), not from SV_Position.w, whose meaning differs between backends (measured: DX12 gives w_clip, the specification says 1 / w_clip).
// The same for a perspective and an orthographic camera.
float MatViewDepth( float3 world )
{
	return dot( world - g_CameraPosition.xyz, g_CameraForward.xyz );
}

struct VertexOutput
{
	float4 Position : SV_POSITION;
	float3 Normal : TEXCOORD0;
	float3 World : TEXCOORD1;
	float2 Uv : TEXCOORD2;
	float4 Color : TEXCOORD3;
	float3 LocalPosition : TEXCOORD4;
	float3 LocalNormal : TEXCOORD5;
	float ForwardDepth : TEXCOORD6; // 頂点でカメラからの前方距離を求め、層の抽出と色の描画で同じ値を補間する。
};

#ifdef MATERIAL_MASKED
// 不透明度がしきい値以下の画素は色・深度を更新しない。
void MatClipOpacity( float Opacity, float Cutoff )
{
	clip( Opacity > Cutoff ? 1.0 : -1.0 );
}
float4 MatMaskedOutput( float4 Color, float Cutoff )
{
	MatClipOpacity( Color.a, Cutoff );
	return float4( Color.rgb, 1.0 );
}
#endif
