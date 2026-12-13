// SPDX-License-Identifier: MIT
#pragma once

struct FViewportInput;

// 別の画面で受けた入力を、通常のキーボードとマウスの読み取りに反映できる実装だけが持つ窓口。
class IViewportInput
{
public:
	// 入力の実装に合わせて解放する。
	virtual ~IViewportInput() = default;
	// ゲームスレッドで一コマ分をコピーする。指定中は実機から読み取らず、空のポインターで通常入力へ戻す。
	virtual void SetViewportInput( const FViewportInput* Input ) = 0;
};
