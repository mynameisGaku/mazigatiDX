// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/World/Definition/WorldDefinition.h"

// ゲームのビルド時に公開された編集項目。既定値は型とメンバー名も持つ。
struct FWorldClassProperty
{
	// 列挙値は内部名と表示名を分け、ワールドには C++ と同じ整数を保存する。
	struct FEnumValue
	{
		FString Name; // C++ の列挙子。
		FString DisplayName; // 選択肢の表示名。省略時は列挙子を使う。
		int32 Value = 0; // 選択順によらず保存する数値。
	};

	FWorldProp Default; // この配置に指定がないときの値。
	float64 Min = 0.0; // 整数または小数で許す下限。
	float64 Max = 0.0; // 整数または小数で許す上限。
	FString DisplayName; // 詳細に表示する見出し。空ならメンバー名を使う。
	FString Category; // 同じ分類の項目をまとめるための名前。
	FString ToolTip; // 項目にマウスを重ねたときだけ表示する補足。
	float32 Step = 0.0f; // ドラッグの刻み。未指定なら型や範囲から決める。
	bool bReadOnly = false; // 表示はするが値の変更と初期化を受け付けない。
	bool bHidden = false; // 一覧と検索結果のどちらにも出さない。
	TArray<FEnumValue> EnumValues; // 列挙型のときだけ選べる項目を持つ。
	FString AssetType; // アセット参照に指定されたモデルや画像などの種類。
	FString DeclaringStruct; // 展開した項目の宣言元。継承した部品の種類も識別する。
	FString DeclaringClass; // 最上位のメンバーを宣言したクラス。保存先は実際に配置した派生クラス。
	FString NativeType; // 列挙や参照の種類まで区別する C++ の型名。
};
