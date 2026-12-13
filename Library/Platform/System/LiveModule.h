// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Platform/ILiveModule.h"
#include "Library/Core/Memory/UniquePtr.h"

namespace NLiveModule
{
	// 呼び出し元が所有するモジュール操作の窓口を作る。未対応の OS では空を返す。
	TUniquePtr<ILiveModule> Create();
}
