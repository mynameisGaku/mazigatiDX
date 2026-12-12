// SPDX-License-Identifier: MIT
// モデルの標準材質は、どちらの方式でも同じグラフを一度だけ評価する。
struct ModelSurfaceValues
{
	float3 BaseColor; // 拡散と金属反射に使う地の色。
	float3 Normal; // 指定がなければ頂点法線を使う。
	float3 Emission; // 光源の影響を受けない発光。
	float Metallic; // 金属度。
	float Roughness; // 粗さ。
	float Specular; // 誘電体の鏡面反射。
	float Opacity; // 切り抜き前の不透明度。
};

ModelSurfaceValues EvaluateModelSurface( VertexOutput i );

#ifdef MODEL_SURFACE_GBUFFER
GBufferOutput main( VertexOutput i )
#else
float4 main( VertexOutput i ) : SV_Target
#endif
{
	ModelSurfaceValues m = EvaluateModelSurface( i );
#ifdef MATERIAL_MASKED
	MatClipOpacity( m.Opacity, MATERIAL_CUTOFF );
#endif
	float3 normal = dot( m.Normal, m.Normal ) > 1.0e-12 ? m.Normal : i.Normal;
	float depth = MatViewDepth( i.World ); // 頂点変形後のカメラ前方距離。
#ifdef MODEL_SURFACE_GBUFFER
#ifdef MODEL_SURFACE_UNLIT
	return PackGBuffer( 0.0, normal, m.Emission, depth / g_Time.z );
#else
	return PackModelSurface( m.BaseColor, normal, m.Emission, depth / g_Time.z, m.Metallic, m.Roughness, m.Specular );
#endif
#else
	float3 color = m.Emission;
#ifndef MODEL_SURFACE_UNLIT
	normal = SubstrateSafeNormalize( normal, float3( 0.0, 1.0, 0.0 ) );
	color += ShadeStandardModel( saturate( m.BaseColor ), normal, saturate( m.Metallic ), saturate( m.Roughness ), m.Specular, g_CameraPosition.xyz - i.World, i.World, i.Position.xy, depth );
#endif
	return float4( color, g_Options.y );
#endif
}
