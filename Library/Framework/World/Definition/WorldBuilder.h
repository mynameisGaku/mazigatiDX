// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/UniquePtr.h"
#include "Library/Framework/World/Definition/WorldDefinition.h"
#include <typeinfo>

// ゲーム開始時の配置とエディター用の出力を同じ C++ の定義から組み立てる。
class FWorldBuilder
{
public:
	// ワールド名を受け取る。配置先のシーンやファイルはまだ必要ない。
	explicit FWorldBuilder( const FString& Name );

	// 変更しない正の番号を指定する。親は後から追加してもよい。戻り値はこの構築器の破棄まで有効。
	FWorldObject& Add( int32 Id, const FString& Name, int32 Parent = WorldNoId );

	// ゲームで登録された C++ アクターの名前も指定する。未登録なら Build が失敗する。
	template<typename T>
	FWorldObject& Spawn( int32 Id, const FString& Name, int32 Parent = WorldNoId )
	{
		return AddActor( typeid( T ), Id, Name, Parent );
	}

	// 光や衝突規則を設定する。個々の配置と一緒に書き出す。
	FWorldSettings& GetSettings() { return Settings; }

	// 親子関係、参照先、数値などを検査し、成功した場合にだけ Out に確定する。
	bool Build( FWorldDefinition& Out, FString& OutError ) const;

private:
	// 登録名を解決する。解決できなかった型を通常のアクターに置き換えない。
	FWorldObject& AddActor( const std::type_info& Type, int32 Id, const FString& Name, int32 Parent );

	FString WorldName; // アセットの表示名。
	FWorldSettings Settings; // 配置全体に適用する設定。
	TArray<TUniquePtr<FWorldObject>> Entries; // 後から追加しても先に取得した親への参照を保つ。
	FString Error; // 登録されていない型を指定した箇所。
};
