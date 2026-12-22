// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/String.h"
#include "Library/Core/Types/TypeDefinition.h"

namespace NJson
{
	class CJsonObject;
}

//=============================================================================
// NAssetFileWriter
//   アセットの保存。一時ファイルに書き終えてから保存先と置き換えるので、途中で失敗しても前の内容が残る。
//   一時ファイルは RootDirectory（Assets）の隣の Intermediate に作る。そこから置き換えられない場合は保存先と同じフォルダーを使う。
//   保存先のフォルダーは呼び出し側で用意する。失敗したら false を返し、一時ファイルは残さない。
//=============================================================================
namespace NAssetFileWriter
{
	// JSON をテキストとして保存する。
	bool SaveJson( const NJson::CJsonObject& Document, const FString& FullPath, const FString& RootDirectory );
	// 渡されたバイト列をそのまま保存する。
	bool SaveBytes( const void* Data, usize Size, const FString& FullPath, const FString& RootDirectory );
}
