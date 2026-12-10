// SPDX-License-Identifier: MIT
#if STATIC_MODEL_TEXTURED
Texture2D ModelDiffuse : register( t0 ); // 材質範囲の拡散画像。
SamplerState ModelSampler : register( s0 ); // モデルの画像の補間。
#endif

// 補間した世界位置と法線から不透明面の光を求める。
float4 main( StaticModelPixelInput input ) : SV_Target0
{
	float3 albedo = input.Diffuse.rgb; // 元モデルの材質色。
#if STATIC_MODEL_TEXTURED
	albedo *= ModelDiffuse.Sample( ModelSampler, input.Uv ).rgb;
#endif
	float squaredLength = dot( input.Normal, input.Normal ); // 補間で打ち消された法線にも G-buffer と同じ向きを使う。
	float3 normal = squaredLength > 1.0e-16 ? input.Normal * rsqrt( max( squaredLength, 1.0e-16 ) ) : float3( 0.0, 1.0, 0.0 );
	return float4( ShadeModelSurface( albedo, normal, input.World, input.Position.xy, input.ViewDepth ), 1.0 );
}
