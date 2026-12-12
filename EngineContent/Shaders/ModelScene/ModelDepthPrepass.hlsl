// SPDX-License-Identifier: MIT
// 頂点変換と切り抜き条件は本描画と共通。色は出力せず、通過した画素だけ深度を書き込む。
#if STATIC_MODEL_MASKED
Texture2D ModelDiffuse : register( t0 ); // 切り抜き用の被覆率が入った拡散画像。
SamplerState ModelSampler : register( s0 ); // 本描画と同じ補間と境界処理。
#endif

void main( StaticModelPixelInput input )
{
#if STATIC_MODEL_MASKED
	ReadStaticModelSurface( input, ModelDiffuse, ModelSampler );
#endif
}
