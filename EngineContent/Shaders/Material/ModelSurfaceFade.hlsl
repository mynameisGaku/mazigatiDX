// SPDX-License-Identifier: MIT
#undef main

// 元の材質が切り抜きと照明を評価した後で、モデル個体の不透明度を適用する。
float4 main( VertexOutput Input ) : SV_Target
{
	float4 Color = MatBoundSurface( Input ); // 色は元の Surface の出力を保持する。
	Color.a *= g_Options.y;
	return Color;
}
