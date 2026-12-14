// SPDX-License-Identifier: MIT
#pragma once
#include "Library/DebugUI/World/WorldClassProperty.h"

// ゲームが公開した型名と継承元。エディターではゲームのコードを読み込まずに選択できる。
struct FWorldClassChoice
{
	FString Name; // ワールドへ保存する名前空間付きの型名。
	FString Parent; // ゲーム側で登録時に指定した基底クラス。
	TArray<FWorldClassProperty> Properties; // 親から引き継いだ項目を含む編集欄。
};
