// SPDX-License-Identifier: MIT
// 環境遮蔽の入力（G-buffer の奥行き・法線）を、遮蔽の計算の規約に直す。GBufferRead.hlsli のあとに置く（G-buffer が t0〜t3）。
// 画面と同じ大きさの 2 枚の描画先へ、同じ四角形を、次のどちらかの定義で 2 回描く（Library/Framework/Render/AmbientOcclusion の CAmbientOcclusion が行う）。
//   OCCLUSION_OUTPUT_DEPTH 1: 前向きの奥行きから作った、透視射影のデバイス深度（近い面 0、遠い面 1。何も描かれていない画素は 1）。32 ビット浮動小数点 1 チャンネル
//   OCCLUSION_OUTPUT_DEPTH 0: 視点空間の法線（x: 右、y: 上、z: 手前向き = カメラの前向きの反対）。16 ビット浮動小数点
// フレームワークのカメラは、前が +Z の左手系で、遮蔽の計算は、前が -Z の右手系なので、法線の Z だけ反転する（X と Y は同じ）。
cbuffer cbOcclusionInputs : register( b4 )
{
	float4 g_OcclusionRight;   // xyz: カメラの右（世界）
	float4 g_OcclusionUp;      // xyz: カメラの上（世界）
	float4 g_OcclusionForward; // xyz: カメラの前（世界）
	float4 g_OcclusionRange;   // x: Near、y: Far
};

struct OcclusionInputsPixel
{
	float4 Position : SV_POSITION;
	float4 Color : COLOR0;
	float2 Uv : TEXCOORD0;
};

float4 main( OcclusionInputsPixel i ) : SV_Target
{
	int3 texel = int3( i.Position.xy, 0 ); // 描画先と G-buffer は、同じ大きさ。画素ごとに 1 対 1 で読む
#if OCCLUSION_OUTPUT_DEPTH
	float normalizedDepth = g_GBufferDepth.Load( texel ).r;
	if ( normalizedDepth >= 1.0 )
	{
		return float4( 1.0, 0.0, 0.0, 1.0 ); // 何も描かれていない画素（空）。遠い面の深度
	}
	float nearPlane = g_OcclusionRange.x;
	float farPlane = g_OcclusionRange.y;
	float viewDepth = max( normalizedDepth * farPlane, nearPlane ); // 前向きの奥行き（Near より手前は、Near）
	// 右手系の透視射影のデバイス深度: Far * ( z - Near ) / ( ( Far - Near ) * z )。近い面 0・遠い面 1。空（1）と区別するため、1 より小さく収める
	float deviceDepth = farPlane * ( viewDepth - nearPlane ) / ( ( farPlane - nearPlane ) * viewDepth );
	return float4( min( deviceDepth, 0.9999999 ), 0.0, 0.0, 1.0 );
#else
	float3 normal = g_GBufferNormal.Load( texel ).xyz; // 世界の法線（何も描かれていない画素は 0）
	return float4( dot( normal, g_OcclusionRight.xyz ), dot( normal, g_OcclusionUp.xyz ), -dot( normal, g_OcclusionForward.xyz ), 1.0 );
#endif
}
