// SPDX-License-Identifier: MIT
#pragma once

//=============================================================================
// NAmbientOcclusionShaders
//   環境遮蔽のシェーダーのうち、ビルドに埋め込む HLSL（G-buffer の入力の変換。EngineContent/Shaders/AmbientOcclusion）。
//   計算シェーダー（DXIL）は、EngineContent/AmbientOcclusion のファイルを、実行時に読む。
//=============================================================================
namespace NAmbientOcclusionShaders
{
	// G-buffer の奥行き・法線を、遮蔽の計算の規約に直すピクセルシェーダー（OCCLUSION_OUTPUT_DEPTH で、出力を切り替える。GBufferRead.hlsli のあとに置く）
	const char* GetInputsSource();
}
