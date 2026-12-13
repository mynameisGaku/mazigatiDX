// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Render/IViewportExchange.h"

// ゲームの描画結果を他の画面に表示できる描画実装だけが持つ窓口。
class ISharedViewport
{
public:
	// 描画実装の解放に合わせて共有画像を破棄する。
	virtual ~ISharedViewport() = default;
	// ゲームの主画面の送信を始める。共有できないときは偽。接続は停止まで借用する。
	virtual bool StartSending( IViewportExchange& Exchange ) = 0;
	// 送信を止めて接続の借用を終える。未開始でも呼べる。
	virtual void StopSending() = 0;
	// 現在のフレームで表示する画像の識別子と寸法を返す。未到着または失敗時の識別子は 0。
	virtual uint64 ReceiveImage( IViewportExchange& Exchange, int32& Width, int32& Height ) = 0;
	// 今回の受信を終了し、描画が終わり次第画像を解放する。
	virtual void ReleaseImages() = 0;
};
