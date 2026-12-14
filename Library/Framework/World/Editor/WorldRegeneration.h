// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/World/Definition/WorldDefinition.h"

// 前回生成した配置に対する変更件数。操作を取り消すときは配置と生成履歴を一緒に戻す。
struct FWorldRegenerationReport
{
	int32 Added = 0; // 新規の配置。
	int32 Updated = 0; // 手直しされていない配置の更新。
	int32 Removed = 0; // 生成側で不要になった配置の削除。
	int32 Preserved = 0; // 編集、手動追加、手動削除を維持した件数。
};

namespace NWorldEdit
{
	// 編集用の複製に生成時の比較情報を記録する。既に記録がある場合や無効な配置では変更しない。
	bool StartGenerated( const FWorldDefinition& Initial, FWorldDefinition& Out );

	// 対応する形式の生成履歴があり、内容の整合性を確認できるかを返す。
	bool IsGenerated( const FWorldDefinition& Current );

	// 固定 ID で照合して手編集を残す。番号の衝突、壊れた参照、循環があれば出力を変更せず失敗する。
	bool Regenerate( const FWorldDefinition& Current, const FWorldDefinition& Fresh, FWorldDefinition& Out, FWorldRegenerationReport& Report, FString& OutError );
}
