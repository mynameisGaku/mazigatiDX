// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/String.h"
#include "Library/Core/Render/ComputeDispatch.h"
#include "Library/Core/Types/TypeTraits.h"
#include "RenderGraphBufferHandle.h"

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
	struct TResourceBinding
	{
		THandle Resource; // 実行完了まで呼び出し側が保持する。
		EAccess Access = EAccess::Read; // グラフが検査する内容の依存。

		// 実行先が発行した有効な番号だけを受け付ける。
		bool IsValid() const { return Resource.IsValid(); }
		// 同じ計算内で重複して使われる資源を調べる。
		bool Matches( const TResourceBinding& Other ) const { return Resource == Other.Resource; }
	};

	// 既存のバッファか、このグラフだけの作業領域の一方を指定する。
	struct FBufferBinding : TResourceBinding<FBufferResourceHandle>
	{
		FRenderGraphBufferHandle Transient; // 実行順が決まってから実体を割り当てる場合だけ指定する。

		// 未設定のままパスへ登録することはできない。
		FBufferBinding() = default;
		// GPU の資源番号をそのまま使う。
		FBufferBinding( FBufferResourceHandle Buffer, EAccess Use = EAccess::Read ) : TResourceBinding{ Buffer, Use } {}
		// 作業領域の最初の利用は全面上書きにする。
		template<typename T, TEnableIfT<bIsSame<T, FRenderGraphBufferHandle>, int32> = 0>
		FBufferBinding( T Buffer, EAccess Use = EAccess::Read ) : TResourceBinding{ {}, Use }, Transient( Buffer ) {}

		// 実体と作業領域の同時指定や、どちらもない指定を拒む。
		bool IsValid() const { return Resource.IsValid() != Transient.IsValid(); }
		// 論理番号と実体の番号は別々に調べる。
		bool Matches( const FBufferBinding& Other ) const { return Transient.IsValid() ? Transient.Value == Other.Transient.Value : Resource == Other.Resource; }
	};

	// 従来のスロット配列をそのまま渡せるように、バッファにだけ作業領域の指定を加える。
	template<typename THandle>
	using TBinding = TConditionalT<bIsSame<THandle, FBufferResourceHandle>, FBufferBinding, TResourceBinding<THandle>>;

	FString Name; // グラフ内で一意なパス名。
	FComputePipelineHandle Pipeline; // 作成済みの計算プログラム。
	uint32 GroupsX = 1; // 横方向のグループ数。
	uint32 GroupsY = 1; // 縦方向のグループ数。
	uint32 GroupsZ = 1; // 奥行き方向のグループ数。
	TArray<TBinding<FBufferResourceHandle>> Buffers; // 定数と読み書きするバッファ。
	TArray<TBinding<FTextureResourceHandle>> Textures; // 各画像の先頭ミップ一段。
};
