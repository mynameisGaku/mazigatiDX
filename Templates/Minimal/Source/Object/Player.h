// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Object/GameObject.h"
#include "Source/Gameplay/PlayerMovement.h"

// キー入力を移動処理に渡し、プレイヤーの位置に四角形を描く。
class CPlayer : public CGameObject
{
public:
	// InPosition は最初の位置（画面の座標。ピクセル）
	explicit CPlayer( const FVector2& InPosition );

	// 入力を読めたときだけ、経過秒数に応じて移動する。
	void Tick( float32 DeltaTime ) override;
	// 現在位置の四角形を描画命令に追加する。
	void Draw( FDrawContext& CommandList ) override;

private:
	CPlayerMovement Movement; // このプレイヤーが持つ移動処理と現在位置。

	// 四角形の半分の大きさ（ピクセル）
	int32 HalfSize = 16;
};
