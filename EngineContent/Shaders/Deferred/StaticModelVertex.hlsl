// SPDX-License-Identifier: MIT
// StaticModelInterface.hlsli に続けてコンパイルする、固定モデル用の頂点シェーダー。
cbuffer StaticModelConstants : register( b5 )
{
	row_major float4x4 WorldMatrix; // モデルから世界への変換。
	row_major float4x4 LocalToClip; // モデルからクリップ座標への変換。
	row_major float4x4 NormalMatrix; // ワールド行列の逆転置。
	float4 DepthParameters; // x: 遠い面の距離の逆数、yz: 光軸の画面上のずれ（正規化座標）、w: 個体の不透明度。
};

// 共通のシェーダー頂点形式。入力の宣言順はFShaderVertex3Dに合わせる。
struct StaticModelVertexInput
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

// 透視射影の位置と奥行き、非一様拡大を考慮した法線、材質の属性を渡す。
StaticModelPixelInput main( StaticModelVertexInput input )
{
	StaticModelPixelInput output;
	float4 local = float4( input.Position, 1.0 );
	output.Position = mul( local, LocalToClip );
	output.Position.xy += DepthParameters.yz * output.Position.w;
	output.World = mul( local, WorldMatrix ).xyz;
	float3 normal = mul( input.Normal, (float3x3)NormalMatrix );
	float normalLength = length( normal );
	output.Normal = normalLength > 1.0e-4 ? normal / normalLength : float3( 0.0, 1.0, 0.0 );
	output.ViewDepth = output.Position.w;
	output.NormalizedDepth = output.ViewDepth * DepthParameters.x;
	output.MaterialAlpha = input.Diffuse.a;
	output.Diffuse = float4( input.Diffuse.rgb, DepthParameters.w );
	output.Uv = input.Uv;
	return output;
}
