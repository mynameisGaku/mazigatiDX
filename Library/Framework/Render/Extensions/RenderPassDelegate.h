// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Types/Callable.h"
#include "Library/Core/Thread/GameThread.h"

class CRenderGraphBuilder;

// ゲームスレッドで一つの描画段階に複数の処理を登録する。各処理はグラフへパスを追加できる。
template<typename TInputs>
class TRenderPassDelegate
{
public:
	using Callback = TCallable<bool( CRenderGraphBuilder&, const TInputs& )>; // この段階にパスを登録する処理。
	// 登録順に呼ぶ。空の処理、別スレッド、番号の枯渇は 0 を返す。
	uint64 Add( Callback Handler );
	// 登録時の番号で外す。別スレッドや不明な番号は失敗する。
	bool Remove( uint64 Handle );
	// ゲームスレッドで登録がある場合だけ true を返す。
	bool IsBound() const;
	// 追加は次回から有効。呼ぶ前に解除された処理は飛ばす。失敗すると後続を呼ばない。
	bool Broadcast( CRenderGraphBuilder& Graph, const TInputs& Inputs ) const;
	// 終了時に登録を外す。古い番号は再発行しない。
	void Clear();

private:
	// 登録者の識別番号とパスを組み立てる処理。
	struct FEntry
	{
		uint64 Handle; // この段階の中で一意の番号。
		TSharedPtr<Callback> Handler; // 実行中の自己解除に備え、呼び出す前に保持する。
	};
	TArray<FEntry> Entries; // 登録順を保持する。
	uint64 NextHandle = 1; // 0 は登録失敗。
};

#include "RenderPassDelegate.inl"
