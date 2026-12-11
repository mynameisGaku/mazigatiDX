// SPDX-License-Identifier: MIT
#if STATIC_MODEL_TEXTURED
Texture2D ModelDiffuse : register( t0 ); // 材質範囲の拡散画像。
SamplerState ModelSampler : register( s0 ); // モデルの画像の補間。
#endif

#if MODEL_SCENE_GBUFFER_DEPTH
Texture2D OpaqueNormal : register( t1 ); // 空の画素は法線がゼロ。遠い面と区別する。
Texture2D OpaqueDepth : register( t2 ); // 固定モデルが書いたカメラ前方の奥行き / Far。
#endif

// 不透明面に隠れていない画素を、このビューの光で照らす。
float4 main( StaticModelPixelInput input ) : SV_Target0
{
	float4 surface = float4( input.Diffuse.rgb, input.MaterialAlpha ); // 画像を持たない面は頂点の色と材質の不透明度を使う。
#if STATIC_MODEL_TEXTURED
	surface = ReadStaticModelSurface( input, ModelDiffuse, ModelSampler );
#endif
#if MODEL_SCENE_GBUFFER_DEPTH
	int3 texel = int3( input.Position.xy, 0 ); // 描画先と G-buffer の寸法は同じ。隣の画素を補間しない。
	float3 opaqueNormal = OpaqueNormal.Load( texel ).xyz; // 不透明面を書いた画素だけを比較する。
	if ( dot( opaqueNormal, opaqueNormal ) > 0.0 && input.NormalizedDepth > OpaqueDepth.Load( texel ).r ) { discard; }
#endif
	float squaredLength = dot( input.Normal, input.Normal ); // 補間で打ち消された法線にも G-buffer と同じ向きを使う。
	float3 normal = squaredLength > 1.0e-16 ? input.Normal * rsqrt( max( squaredLength, 1.0e-16 ) ) : float3( 0.0, 1.0, 0.0 );
	return float4( ShadeModelSurface( surface.rgb, normal, input.World, input.Position.xy, input.ViewDepth ), surface.a * input.Diffuse.a );
}
