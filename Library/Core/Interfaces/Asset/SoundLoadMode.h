// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// 音の読み込み時にバックエンドへ指定するデータの保持方法。
enum class ESoundLoadMode : uint8
{
	// 全体をメモリに展開する。短い効果音を重ねて再生するときに使う。
	Memory,
	// 再生しながらファイルを読む。対応の有無や同時再生数はバックエンドによる。
	Stream,
};
