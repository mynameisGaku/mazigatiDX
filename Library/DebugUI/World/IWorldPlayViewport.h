// SPDX-License-Identifier: MIT
#pragma once

// ワールドの中央領域だけをゲームの表示と操作に貸し出す。
class IWorldPlayViewport
{
public:
	// 利用側は参照を借りるだけで、再生の寿命は起動元が管理する。
	virtual ~IWorldPlayViewport() = default;
	// 現在のパネルの空き領域にゲームの画面を表示する。
	virtual void DrawPlayViewport() = 0;
};
