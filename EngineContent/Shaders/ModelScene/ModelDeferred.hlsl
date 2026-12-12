// SPDX-License-Identifier: MIT
// ShaderRect が画面の頂点から渡す位置と画像座標。
struct ModelLightingPixel
{
	float4 Position : SV_POSITION; // 出力する画素の位置。
	float4 Color : COLOR0; // ShaderRect の頂点出力 v1。UV を同じ v2 で受けるために含める。
	float2 Uv : TEXCOORD0; // 同じ大きさの G-buffer の画像座標。
};

// 面を記録した画素だけを照らす。背景には呼び出し側の色が残る。
float4 main( ModelLightingPixel input ) : SV_Target0
{
	GBufferSample surface = LoadGBuffer( input.Uv ); // 深度から世界位置を復元した面。
	if ( !surface.bCovered )
	{
		discard;
	}
	float viewDepth = surface.NormalizedDepth * g_GBufferCameraPosition.w; // 世界位置を復元した画素と同じ奥行きで区画を選ぶ。
	if ( surface.Roughness >= 0.0 )
	{
		float3 lit = ShadeStandardModel( surface.Albedo, surface.Normal, surface.Metallic, surface.Roughness, surface.Specular, g_GBufferCameraPosition.xyz - surface.World, surface.World, input.Position.xy, viewDepth );
		return float4( surface.Emission + lit, 1.0 );
	}
	return float4( surface.Emission + ShadeModelSurface( surface.Albedo, surface.Normal, surface.World, input.Position.xy, viewDepth ), 1.0 );
}
