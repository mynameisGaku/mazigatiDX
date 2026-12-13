// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Input/EKey.h"
#include "Library/Framework/Input/MouseState.h"

// ビューポートに入力された一回分の操作。受け取り側でゲームと自由カメラのどちらかへ渡す。
struct FViewportInput
{
	bool Keys[static_cast<int32>( EKey::Count )] = {}; // エディター用の操作を除いた押下状態。
	FMouseState Mouse; // 表示の余白と倍率を除いたゲーム画面上の位置とボタン。
	bool bObserver = false; // 真のときはゲームの操作を解放して視点だけを動かす。
};
