// SPDX-License-Identifier: MIT
// 固定モデルの頂点シェーダーから、G-bufferまたは利用者の画素シェーダーへ渡す値。
struct StaticModelPixelInput
{
	float4 Position : SV_POSITION; // 画面位置。
	float3 Normal : TEXCOORD0; // 世界の法線。補間後に正規化する。
	float3 World : TEXCOORD1; // 世界の位置。
	float ViewDepth : TEXCOORD2; // カメラの前向きに測った距離。
	float2 Uv : TEXCOORD3; // 選んだ段の材質画像の座標。
	float NormalizedDepth : TEXCOORD4; // ViewDepth を Far で割った G-buffer の奥行き。
	float MaterialAlpha : TEXCOORD5; // 個体の不透明度を掛ける前の材質の被覆率。
	float4 Diffuse : COLOR0; // RGB は元の材質色、α は個体の不透明度。
};

#if defined( STATIC_MODEL_TEXTURED ) && STATIC_MODEL_TEXTURED
#if defined( STATIC_MODEL_MASKED ) && STATIC_MODEL_MASKED
cbuffer StaticModelOpacityMask : register( b12 )
{
	float4 ModelMaskParameters; // x は材質の切り抜きしきい値、y は拡散画像の有無。
};
#endif

// 拡散画像と頂点色を合わせ、切り抜いた画素は色と深度の出力前に捨てる。
float3 ReadStaticModelAlbedo( StaticModelPixelInput input, Texture2D sourceTexture, SamplerState sourceSampler )
{
#if defined( STATIC_MODEL_MASKED ) && STATIC_MODEL_MASKED
	float4 texel = ModelMaskParameters.y > 0.0 ? sourceTexture.Sample( sourceSampler, input.Uv ) : float4( 1.0, 1.0, 1.0, 1.0 );
	clip( input.MaterialAlpha * texel.a - ModelMaskParameters.x );
	return input.Diffuse.rgb * texel.rgb;
#else
	return input.Diffuse.rgb * sourceTexture.Sample( sourceSampler, input.Uv ).rgb;
#endif
}
#endif
