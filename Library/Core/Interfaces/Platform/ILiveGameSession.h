// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// エディターのコンパイル操作を、同じプロジェクトの起動中のゲームに渡す。
class ILiveGameSession
{
public:
	// ゲームの終了やエディターを閉じた後に、要求を次の起動に残さない。
	virtual ~ILiveGameSession() = default;
	// ゲーム側で一度だけ要求を受け取る。待機中なら偽。
	virtual bool TakeRequest() = 0;
	// ゲーム側からログの番号と結果を返す。結果は処理中なら 0、失敗なら負、成功なら世代番号。
	virtual void Report( int64 BuildId, int32 Result ) = 0;
	// エディター側でログの番号と結果を受け取る。完了または接続が失われたら真。
	virtual bool Poll( int64& BuildId, int32& Result ) = 0;
};
