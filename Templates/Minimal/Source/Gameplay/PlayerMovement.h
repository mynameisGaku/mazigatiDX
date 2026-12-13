// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Math/Vector2.h"

// ゲーム側のクラス。入力機器や描画先に依存せず、プレイヤーの現在位置を更新する。
class CPlayerMovement
{
public:
	// 初期位置を画面左上からのピクセル数で受け取る。
	explicit CPlayerMovement( const FVector2& InPosition );

	// 各軸が -1、0、1 の移動方向と経過秒数を受け取り、四角形が画面内に収まる位置まで進める。
	void Move( FVector2 Direction, float32 DeltaTime, int32 HalfSize );

	// 現在の中心座標を返す。参照はプレイヤーが存在する間だけ有効。
	const FVector2& GetPosition() const;

private:
	FVector2 Position; // 端数を含む中心座標。速度を変えても同じ値から移動を続ける。
};
