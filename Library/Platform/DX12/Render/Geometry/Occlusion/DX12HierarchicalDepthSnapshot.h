// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/TypeDefinition.h"
#include "Library/Platform/System/WindowsInclude.h"
#include <d3d12.h>
#include <wrl/client.h>

// 一つの描画先パスを始めた時点の最遠深度。記録した GPU 命令が終わるまで参照を保つ。
struct FDX12HierarchicalDepthSnapshot
{
	Microsoft::WRL::ComPtr<ID3D12Resource> Buffer; // 半分の大きさから 1×1 までの全段を、行の折り返しに隙間を入れず並べた深度。
	Microsoft::WRL::ComPtr<ID3D12Resource> SourceDepth; // 最初の段を生成するときに読む D32 の実体。
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> SourceHeap; // 元深度を浮動小数点画像として参照する GPU 記述子。
	uint32 Width = 0; // 縮小前の深度画像の幅。
	uint32 Height = 0; // 縮小前の深度画像の高さ。
	uint64 AllocationBytes = 0; // このバッファの GPU 割当量。配置に使う境界まで切り上げた値。

	// 判定シェーダーが読む先頭アドレス。生成していなければ 0 を返す。
	D3D12_GPU_VIRTUAL_ADDRESS GetGpuAddress() const { return Buffer ? Buffer->GetGPUVirtualAddress() : 0; }

	// 元深度の各画素と描画位置が対応し、通常深度の全範囲を使うか。
	static bool MatchesViewport( const D3D12_VIEWPORT &Viewport, uint32 DepthWidth, uint32 DepthHeight )
	{
		const bool bValidSize = DepthWidth && DepthHeight && DepthWidth <= D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION && DepthHeight <= D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION; // 各段に含められる元の寸法。
		return bValidSize && Viewport.TopLeftX == 0.0f && Viewport.TopLeftY == 0.0f && Viewport.Width == static_cast<float32>( DepthWidth ) && Viewport.Height == static_cast<float32>( DepthHeight ) && Viewport.MinDepth == 0.0f && Viewport.MaxDepth == 1.0f;
	}
};
