// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Platform/ILiveGameSession.h"
#include "Library/Core/Interfaces/Platform/ILiveModule.h"
#include "Library/Core/Memory/UniquePtr.h"

namespace NLiveModule
{
	// 呼び出し元が所有するモジュール操作の窓口を作る。未対応の OS では空を返す。
	TUniquePtr<ILiveModule> Create();
	// 対応する開発ツールが手前にある間だけ、Ctrl+Alt+F11 が押されているかを返す。
	bool IsIDECompileShortcutDown();
	// 同じプロジェクトのゲームで要求を受け付けるか、エディターから要求する。失敗時は空で、受付先の有無を別に返す。
	TUniquePtr<ILiveGameSession> OpenGameSession( const FString& Root, bool bGame, bool* bGameFound = nullptr );
}
