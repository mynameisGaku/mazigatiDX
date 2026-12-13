// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/LiveCoding/LiveModuleFrame.h"

// 新規の呼び出し規約では上位 16 ビットにフレームのサイズを記録する。
template<typename TFrame>
inline constexpr unsigned LiveFrameSize = sizeof( TFrame );

// 既存のエディター用 DLL は版番号だけを渡す。
template<>
inline constexpr unsigned LiveFrameSize<FLiveModuleFrame> = 0;

// DLL とホストの呼び出し規約。フレームの型ごとに関数の引数を固定する。
template<typename TFrame>
struct TLiveModuleAPI
{
	static_assert( sizeof( TFrame ) <= 0xffff && TFrame::Version <= 0xffff );
	static constexpr unsigned Version = ( LiveFrameSize<TFrame> << 16 ) | TFrame::Version; // 呼び出し規約を変更したら番号を進める。
	static constexpr unsigned Capacity = 64; // 更新をまたいで保持する数値の個数。
	unsigned InterfaceVersion = Version; // DLL をコンパイルしたときの規約。
	unsigned ByteSize = sizeof( TLiveModuleAPI ); // 構造体の大きさが一致しない DLL を拒否する。
	unsigned StateVersion = 1; // 状態の意味が変わる場合は番号を進める。
	bool ( *Prepare )( double* State, bool bRestored ) noexcept = nullptr; // 新しい状態を確認し、適用できない場合は偽を返す。
	void ( *Update )( double* State, TFrame* Frame ) noexcept = nullptr; // ゲームスレッド上で呼び、引数を持ち出さない。
	void ( *Shutdown )( double* State ) noexcept = nullptr; // 解放前にモジュール専用の処理を終了する。省略可。
};

// エディター向け DLL の関数表。旧版とサイズ、順番、関数の型が一致する。
using FLiveModuleAPI = TLiveModuleAPI<FLiveModuleFrame>;

// 別の版の状態を新しい配列に移す任意の関数。偽を返せば旧版の実行を続ける。
using FMigrateLiveModuleState = bool ( * )( unsigned PreviousVersion, const double* Previous, double* Pending ) noexcept;

// モジュールが公開する GetLiveModuleAPI の型。アドレスは解放前まで有効。
using FGetLiveModuleAPI = const FLiveModuleAPI* ( * )() noexcept;
