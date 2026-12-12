// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/String.h"

// 計算プログラムの名前と、実行先で読めるコンパイル済みファイルの対応を提供する。
class IComputeShaderAssets
{
public:
	// 実装の寿命はアプリが管理する。利用側はファイル名だけを受け取る。
	virtual ~IComputeShaderAssets() = default;
	// ゲームスレッドで拡張子を含まない仮想パスを渡す。未対応や空の入力は空文字列。読み込みは呼び出し側で行う。
	virtual FString GetComputeShaderAssetPath( const FString& LogicalPath ) const = 0;
};
