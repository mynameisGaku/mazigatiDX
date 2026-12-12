// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/String.h"
#include "Library/Core/Render/ComputeDispatch.h"

// 一つの計算パス。画像とバッファはそれぞれプログラムの登録順に並べる。
struct FRenderGraphComputePassDesc
{
	// 計算が使う範囲の初期化方法。書き込み可能なスロットでも既存値を使う場合は ReadWrite を指定する。
	enum class EAccess : uint8
	{
		Read, // 直前の内容を読む。
		Write, // 既存の内容に依存せず全体を上書きする。
		ReadWrite // 初期化済みの内容を読み書きするか、一部だけを書き換える。
	};

	// 一つの資源番号と、そのスロットでの用途を対にする。
	template<typename THandle>
	struct TBinding
	{
		THandle Resource; // 実行完了まで呼び出し側が保持する。
		EAccess Access = EAccess::Read; // グラフが検査する内容の依存。
	};

	FString Name; // グラフ内で一意なパス名。
	FComputePipelineHandle Pipeline; // 作成済みの計算プログラム。
	uint32 GroupsX = 1; // 横方向のグループ数。
	uint32 GroupsY = 1; // 縦方向のグループ数。
	uint32 GroupsZ = 1; // 奥行き方向のグループ数。
	TArray<TBinding<FBufferResourceHandle>> Buffers; // 定数と読み書きするバッファ。
	TArray<TBinding<FTextureResourceHandle>> Textures; // 各画像の先頭ミップ一段。
};
