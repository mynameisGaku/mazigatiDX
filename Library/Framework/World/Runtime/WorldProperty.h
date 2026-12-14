// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/World/Definition/WorldDefinition.h"

struct FGXType;

namespace NWorldProperty
{
	// 編集と生成の両方で型と範囲をそろえる。型の不一致や無効な数値では値を変更せず失敗する。
	bool Normalize( FWorldProp& Value, EWorldPropType Type, float64 Min, float64 Max, const FString& AssetType = FString() );

	// 旧名を別の項目が使う場合と、新名に保存済みの場合を除き、配置したアクターの旧値を返す。値がなければ nullptr。
	const FWorldProp* FindLegacyActorProperty( const FWorldObject& Placement, const FGXType* Type, const FString& OldName, const FString& NewName );

	// 編集候補と実行時の照合に使う拡張子。未対応の種類では空を返す。
	const TArray<FString>& GetAssetExtensions( const FString& AssetType );
}
