// SPDX-License-Identifier: MIT
// G-buffer へ書く（Library/Framework/Render/Deferred/GBuffer.h の EGBufferTarget と、同じ並びの 4 つの出力）。
// ジオメトリのパスのピクセルシェーダーが、PackGBuffer の結果をそのまま返す。
//   SV_Target0: 地の色 rgb（8 ビット）
//   SV_Target1: 世界の法線 xyz（16 ビットの浮動小数点。長さ 1）
//   SV_Target2: 深度 = カメラの前向きの奥行き / Far（32 ビットの浮動小数点 1 チャンネル。何も描かれていない画素は 1）
//   SV_Target3: 自分で光る色 rgb（16 ビットの浮動小数点。1 を超えてよい）
struct GBufferOutput
{
	float4 Albedo : SV_Target0;
	float4 Normal : SV_Target1;
	float4 Depth : SV_Target2;
	float4 Emission : SV_Target3;
};

// albedo: 地の色。normal: 世界の法線（長さは問わない）。emission: 自分で光る色。
// normalizedDepth: 面のカメラの前向きの奥行きを Far で割った値。頂点シェーダーが、クリップ座標の w（= 奥行き）を渡して補間すると、画素ごとの値になる
GBufferOutput PackGBuffer( float3 albedo, float3 normal, float3 emission, float normalizedDepth )
{
	GBufferOutput output;
	output.Albedo = float4( albedo, 1.0 );
	float squaredLength = dot( normal, normal ); // 補間で法線が打ち消されても、面を示す単位法線を必ず残す。
	float3 unitNormal = squaredLength > 1.0e-16 ? normal * rsqrt( max( squaredLength, 1.0e-16 ) ) : float3( 0.0, 1.0, 0.0 );
	output.Normal = float4( unitNormal, 1.0 );
	output.Depth = float4( normalizedDepth, 0.0, 0.0, 1.0 );
	output.Emission = float4( emission, 1.0 );
	return output;
}

// 金属度・粗さ・鏡面反射を既存の三枚に格納する。法線の w は従来の面で 1、標準材質で -1 ～ -2。
GBufferOutput PackModelSurface( float3 albedo, float3 normal, float3 emission, float normalizedDepth, float metallic, float roughness, float specular )
{
	GBufferOutput output = PackGBuffer( albedo, normal, emission, normalizedDepth );
	output.Albedo.a = saturate( metallic );
	output.Normal.a = -1.0 - saturate( roughness );
	output.Emission.a = specular;
	return output;
}
