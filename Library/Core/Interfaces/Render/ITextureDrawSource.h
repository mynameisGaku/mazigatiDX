// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Render/TextureDrawView.h"
#include "Library/Core/Render/TextureResourceHandle.h"

// 画像の所有・読み込みから描画側を切り離す。異なるAPI間でBindingを共有しない。
class ITextureDrawSource
{
public:
	// 窓口経由の破棄を許可する。
	virtual ~ITextureDrawSource() = default;
	// 有効な登録画像だけ返す。出力は次のフレーム開始まで有効。失敗時は出力を保つ。
	virtual bool GetTextureDrawView( int32 Handle, FTextureDrawView& Out ) = 0;
	// 登録番号の、GPU 資源の番号（計算シェーダーへ渡すときに使う。描画先・計算が書ける画像も含む）。解決できない・対応しない実装は false（出力を保つ）
	virtual bool GetTextureResource( int32 /*Handle*/, FTextureResourceHandle& /*Out*/ ) { return false; }
};
