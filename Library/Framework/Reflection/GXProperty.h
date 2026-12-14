// SPDX-License-Identifier: MIT
#pragma once
#include <typeinfo>
#include "Library/Core/Types/Callable.h"
#include "Library/Framework/World/Definition/WorldDefinition.h"

// 一つのメンバーの公開情報。読み書きは所有する型を照合してから行う。
struct FGXProperty
{
	FString Name; // 宣言元のメンバー名。
	FString TypeName; // 構造体と列挙型では名前空間を含む型名。
	FWorldProp Default; // 値の型と初期値。構造体では子の項目がそれぞれ保持する。
	float64 Min = 0; // 数値の下限。
	float64 Max = 0; // 数値の上限。
	FString DisplayName; // 表示名。省略時はメンバー名。
	FString Category; // 詳細パネルでまとめる項目名。
	FString ToolTip; // 項目の補足。
	float64 Step = 0; // ドラッグの刻み。0 なら表示側で決める。
	bool bReadOnly = false; // 設定からの変更を禁止する。
	bool bHidden = false; // 詳細に出さず設定からの変更も受け付けない。
	bool bStruct = false; // ドットの先に別のメンバーを持つ。
	bool bEnum = false; // 列挙型に存在する整数に限定する。
	FString AssetType; // パスが指す素材の種類。アセット参照以外は空。

private:
	friend struct FGXType;
	const std::type_info* OwnerType = nullptr; // メンバーを宣言した C++ の型。
	const std::type_info* MemberType = nullptr; // 名前から引いた構造体や列挙型が実物か確認する。
	TCallable<const void*( const void* )> Address; // 所有者から実際のメンバーを取得する。
	FWorldProp ( *Read )( const void*, const FString& ) = nullptr; // 実際のメンバーから保存用の値を作る。
	bool ( *Write )( void*, const FWorldProp& ) = nullptr; // アセットの読み込みに失敗したら代入せず偽を返す。
};
