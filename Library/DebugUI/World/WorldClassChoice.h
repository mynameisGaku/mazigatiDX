// SPDX-License-Identifier: MIT
#pragma once
#include "Library/DebugUI/World/WorldClassProperty.h"

// ゲームが公開した型名と継承元。エディターではゲームのコードを読み込まずに選択できる。
struct FWorldClassChoice
{
	// 各分類のメンバーと子分類を宣言順に記録し、描画ごとの文字列分割を省く。
	struct FCategory
	{
		FString Label; // この階層だけの表示名。
		TArray<int32> Fields; // 直下に並べる項目の番号。
		TArray<int32> Children; // 直下の分類の番号。
	};

	FString Name; // ワールドへ保存する名前空間付きの型名。
	FString Parent; // ゲーム側で登録時に指定した基底クラス。
	TArray<FWorldClassProperty> Properties; // 親から引き継いだ項目を含む編集欄。
	FString DisplayName; // 詳細やクラス一覧で型名の代わりに表示する名前。
	FString ToolTip; // クラス一覧でマウスを重ねたときに表示する補足。
	TArray<FCategory> Categories; // 先頭が未分類の項目と最上位の分類を持つ。
};
