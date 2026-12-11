// SPDX-License-Identifier: MIT
// GBufferWrite.hlsli と StaticModelInterface.hlsli に続けてコンパイルする。
#if STATIC_MODEL_TEXTURED
Texture2D DiffuseTexture : register( t0 ); // この材質範囲だけが使う拡散画像。
SamplerState DiffuseSampler : register( s0 ); // 呼び出し側の貼り方。
#endif

// 固定モデルの拡散色と世界法線を保存する。元モデルに発光はない。
GBufferOutput main( StaticModelPixelInput input )
{
	float3 color = input.Diffuse.rgb;
#if STATIC_MODEL_TEXTURED
	color = ReadStaticModelAlbedo( input, DiffuseTexture, DiffuseSampler );
#endif
	return PackGBuffer( color, input.Normal, float3( 0.0, 0.0, 0.0 ), input.NormalizedDepth );
}
