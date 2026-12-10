// SPDX-License-Identifier: MIT
// 固定モデルの頂点シェーダーから、G-bufferまたは利用者の画素シェーダーへ渡す値。
struct StaticModelPixelInput
{
	float4 Position : SV_POSITION; // 画面位置。
	float3 Normal : TEXCOORD0; // 世界の法線。補間後に正規化する。
	float3 World : TEXCOORD1; // 世界の位置。
	float ViewDepth : TEXCOORD2; // カメラの前向きに測った距離。
	float2 Uv : TEXCOORD3; // 選んだ段の材質画像の座標。
	float NormalizedDepth : TEXCOORD4; // ViewDepth を Far で割った G-buffer の奥行き。
	float4 Diffuse : COLOR0; // 元の材質色を含む頂点色。
};
