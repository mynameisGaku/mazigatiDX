// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

class IPlatform;
struct FAssetToolsState;

// ウィンドウを閉じる操作を受け取り、保存していない変更があれば確認してから終了する。
class CEditorExitConfirmation
{
public:
	// 画面を描いている間に毎フレーム呼ぶ。最初の呼び出しから、閉じる操作を保留にする。
	void Draw( IPlatform& Platform, FAssetToolsState& Tools );

private:
	// 閉じる操作を受けてから、答えをもらうまでの段階。
	enum class EPhase : uint8
	{
		Idle,
		Requested,
		Confirming,
	};

	// 確認の画面を描き、選んだ操作を実行する。
	void DrawDialog( IPlatform& Platform, FAssetToolsState& Tools, const char* Title );

	EPhase Phase = EPhase::Idle; // 現在の段階。
	bool bSaveFailed = false; // 保存できなかった文書の理由を表示する印。
};
