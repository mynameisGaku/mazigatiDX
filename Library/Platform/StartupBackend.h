// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Platform/BackendSelection.h"
#include "Library/Core/Render/RenderLook.h"

// ゲーム開始前に一つの実装を選び、エンジンが終了するまで全スレッドに同じ選択を公開する。
class CStartupBackend
{
public:
	// まだ選択を公開しない。起動スレッドで一度だけ Select を呼ぶ。
	CStartupBackend() = default;
	// 全サブシステムとワーカーの終了後に選択を解除する。
	~CStartupBackend();
	// 一つの起動に対して所有者を一つに限る。
	CStartupBackend( const CStartupBackend& ) = delete;
	// 公開中の選択をほかの所有者に移さない。
	CStartupBackend& operator=( const CStartupBackend& ) = delete;
	// 引数とプロジェクト設定で未指定の場合だけ PreferredAPI を優先する。同一スレッドの入れ子では親と同じ選択だけを許可する。
	bool Select( const FString& CommandLine, const FString& ProjectAPI, FString& OutError, ERenderLook ProjectLook = ERenderLook::Compat, const FString& PreferredAPI = {} );
	// 起動中のプロジェクトが選んだ描画品質を返す。起動前と終了後は互換設定。
	static ERenderLook GetProjectLook();
	// 確定後にログに表示する選択元。選択前は空文字列。
	const char* GetSource() const { return Source; }

private:
	const char* Source = ""; // 公開に成功した場合だけ選択元の固定文字列を指す。
};
