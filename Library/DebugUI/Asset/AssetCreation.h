// SPDX-License-Identifier: MIT
#pragma once
#include "AssetBrowser.h"

namespace NAssetCreation
{
	// 既存のファイル名と重ならない相対パスを拡張子なしで提案する。未対応の種類は空。
	FString SuggestPath( const FString& Root, EAssetBrowserKind Kind );

	// Root 直下または末尾が / の既存の相対フォルダーに一階層だけ作る。同名・リンク・無効な名前は理由を返して拒否する。
	bool CreateFolder( const FString& Root, const FString& Parent, const FString& Name, FString& OutFolder, FString& OutError );

	// Root 以下に新しい文書を作る。成功時は拡張子込みの相対パス、失敗時は空のパスと理由を返す。
	bool Create( const FString& Root, EAssetBrowserKind Kind, const FString& RelativePath, FString& OutPath, FString& OutError );

	// 編集中の CurrentPath と同じ文書だけを置換する。新規なら空を渡す。失敗時は元の文書を残し、空のパスと理由を返す。
	bool SaveDocument( const FString& Root, EAssetBrowserKind Kind, const FString& RelativePath, const FString& CurrentPath, const FString& Text, FString& OutPath, FString& OutError );
}
