// SPDX-License-Identifier: MIT
// 金・青の材質を持つ固定モデルを、広場と同じライトで直接照らす。
#if STATIC_MODEL_TEXTURED
Texture2D ModelDiffuse : register( t1 ); // t0 はクラスタごとのライト一覧。
SamplerState ModelSampler : register( s0 ); // 描画全体で共有するサンプラー。ライト一覧は Load で直接読む。
#endif

float4 main( StaticModelPixelInput i ) : SV_Target0
{
	float3 color = i.Diffuse.rgb; // この材質の地の色。
#if STATIC_MODEL_TEXTURED
	color = ReadStaticModelAlbedo( i, ModelDiffuse, ModelSampler );
#endif
	return float4( ShadeView( color, normalize( i.Normal ), float3( 0, 0, 0 ), i.World, i.NormalizedDepth, i.Position.xy, 1.0 ), 1.0 );
}
