// SPDX-License-Identifier: MIT
// 環境遮蔽の最後の計算: 1 チャンネルの可視率（R8）を、描画から読める RGBA8 の画像へ広げる（R = G = B = 可視率、A = 1）。
// R8 の画像は、計算で書けても、描画からは読めないので、このひと手間で、ふつうの画像として読めるようにする。
// DXIL は Tools/BuildAmbientOcclusionShaders.ps1 が作る（cs_6_0）。定数の並びは、Library/Framework/Render/AmbientOcclusion の FOcclusionExpandConstants と同じ。
cbuffer cbExpand : register( b0 )
{
	uint2 g_Size; // 画像の大きさ（画素）。書き込み範囲の端を守る
	uint2 g_Padding;
};

Texture2D<float> g_Visibility : register( t0 );
RWTexture2D<float4> g_Output : register( u0 );

[numthreads( 8, 8, 1 )]
void main( uint3 id : SV_DispatchThreadID )
{
	if ( id.x < g_Size.x && id.y < g_Size.y )
	{
		float visibility = g_Visibility.Load( int3( id.xy, 0 ) );
		g_Output[id.xy] = float4( visibility, visibility, visibility, 1.0 );
	}
}
