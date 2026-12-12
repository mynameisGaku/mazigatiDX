// SPDX-License-Identifier: MIT
#if STATIC_MODEL_TEXTURED
Texture2D ModelDiffuse : register( t0 ); // 材質範囲の拡散画像。
SamplerState ModelSampler : register( s0 ); // モデルの画像の補間。
#endif

// 描画先の深度を通る画素を、このビューの光で照らす。
float4 main( StaticModelPixelInput input ) : SV_Target0
{
	float4 surface = float4( input.Diffuse.rgb, input.MaterialAlpha ); // 画像を持たない面は頂点の色と材質の不透明度を使う。
#if STATIC_MODEL_TEXTURED
	surface = ReadStaticModelSurface( input, ModelDiffuse, ModelSampler );
#endif
	float squaredLength = dot( input.Normal, input.Normal ); // 補間で打ち消された法線にも G-buffer と同じ向きを使う。
	float3 normal = squaredLength > 1.0e-16 ? input.Normal * rsqrt( max( squaredLength, 1.0e-16 ) ) : float3( 0.0, 1.0, 0.0 );
	return float4( ShadeModelSurface( surface.rgb, normal, input.World, input.Position.xy, input.ViewDepth ), surface.a * input.Diffuse.a );
}
