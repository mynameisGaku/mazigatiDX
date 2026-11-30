// SPDX-License-Identifier: MIT
#include "DX12BlendState.h"

void NDX12BlendState::ConfigureSceneCoverage( D3D12_RENDER_TARGET_BLEND_DESC& Blend, bool bBlend, EGeometryBlend Mode )
{
	if ( !Blend.BlendEnable )
	{
		// 上書きの描画も、アルファだけは max で積むので、混ぜる状態にして、色は上書きの係数にする
		Blend.BlendEnable = TRUE;
		Blend.SrcBlend = D3D12_BLEND_ONE;
		Blend.DestBlend = D3D12_BLEND_ZERO;
		Blend.BlendOp = D3D12_BLEND_OP_ADD;
	}
	const bool bOver = bBlend && ( Mode == EGeometryBlend::Alpha || Mode == EGeometryBlend::PremultipliedAlpha );
	Blend.SrcBlendAlpha = D3D12_BLEND_ONE;
	Blend.DestBlendAlpha = bOver ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_ONE;
	Blend.BlendOpAlpha = bOver ? D3D12_BLEND_OP_ADD : D3D12_BLEND_OP_MAX;
}
