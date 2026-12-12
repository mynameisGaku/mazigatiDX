// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/String.h"

// 配置タブで使うプロジェクト別の履歴と表示設定。編集画面のスレッドから操作する。
class CWorldPlacementHistory
{
public:
	// アセットのルートが変わったときだけ読み直す。未作成や破損時は既定値で編集を続ける。
	void Load( const FString& AssetRoot );
	// 配置した項目の言語に依存しない名前を先頭へ移す。空の名前は無視する。
	void Record( const FString& Key );
	// 指定した名前をお気に入りに追加または解除する。空の名前は無視する。
	void ToggleFavorite( const FString& Key );
	// 指定した名前がお気に入りに登録されているかを返す。
	bool IsFavorite( const FString& Key ) const;
	// 最近の配置を新しい順に返す。次の変更まで参照できる。
	const TArray<FString>& GetRecent() const;
	// カテゴリーのアイコンに名前を添えるかを返す。
	bool ShowLabels() const;
	// カテゴリー名の表示と非表示を切り替える。
	void ToggleLabels();

private:
	// 明示的な操作の後だけ保存する。既存の内容を解釈できない場合は書き換えない。
	void Save() const;

	FString LoadedRoot; // 表示中のプロジェクトのアセットフォルダー。
	FString SavedDirectory; // ゲームの配布対象から外した設定の保存先。
	TArray<FString> Recent; // 直近の配置。項目ごとに最後の一度だけを残す。
	TArray<FString> Favorites; // 言語を切り替えても変化しない項目名。
	bool bShowLabels = true; // 最初はアイコンと名前を併記する。
};
