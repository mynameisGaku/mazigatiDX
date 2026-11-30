// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Render/RenderLook.h"

// DX12 の見た目の水準を、起動オプションから読む（本体・描画の実行・シェーダーのサービスが、同じ読み方をする）
namespace NDX12RenderLook
{
	// --dx12-look=compat | standard（既定は compat）。読めない値なら compat を返し、bOutValid（任意）を false にする
	ERenderLook GetRequested( bool* bOutValid = nullptr );
}
