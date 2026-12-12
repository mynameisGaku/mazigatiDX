// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/LiveCoding/LiveModuleFrame.h"

// DLL とエディターの呼び出し規約。メモリ管理と状態の所有はエディターが受け持つ。
struct FLiveModuleAPI
{
	static constexpr unsigned Version = 1; // 呼び出し規約を変更したら番号を進める。
	static constexpr unsigned Capacity = 64; // 更新をまたいで保持する数値の個数。
	unsigned InterfaceVersion = Version; // DLL をコンパイルしたときの規約。
	unsigned ByteSize = sizeof( FLiveModuleAPI ); // 構造体の大きさが一致しない DLL を拒否する。
	unsigned StateVersion = 1; // 状態の意味が変わる場合は番号を進めて初期化する。
	bool ( *Prepare )( double* State, bool bRestored ) noexcept = nullptr; // 新しい状態を確認し、適用できない場合は偽を返す。
	void ( *Update )( double* State, FLiveModuleFrame* Frame ) noexcept = nullptr; // ゲームスレッド上で呼び、引数を持ち出さない。
	void ( *Shutdown )( double* State ) noexcept = nullptr; // 解放前にモジュール専用の処理を終了する。省略可。
};

// モジュールが公開する GetLiveModuleAPI の型。アドレスは解放前まで有効。
using FGetLiveModuleAPI = const FLiveModuleAPI* ( * )() noexcept;
