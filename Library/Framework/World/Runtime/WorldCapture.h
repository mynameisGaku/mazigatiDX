// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/String.h"
#include "Library/Core/Memory/SharedPtr.h"

class CScene;
struct FWorldDefinition;

// 再生時に毎回作り直す表示やタグの補助物。保存したくない物体にも AddData で付けられる。
struct FWorldCaptureExclusion
{
	TSharedPtr<FWorldDefinition> PlayDefinition; // 再生用の表示だけが、全配置物を消した後も元の設定を保持する。
};

namespace NWorld
{
	// ゲームスレッドで生存中の配置を複製する。直接生成した物体は AddData( FWorldObject ) で素材などの初期値を補える。
	// 保存できない値や重複した固定番号があれば Out は変えず、OutError に原因を返す。
	bool CaptureScene( const CScene& Scene, FWorldDefinition& Out, FString& OutError );
}
