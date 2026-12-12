// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// 描画以外の各機能を担当する実装。起動時に使うものだけを作る。
enum class EPlatformServiceProvider : uint8
{
	Unavailable, // 対応する実装を作らない。
	DxLib,       // DxLib が管理する機能を使う。
	Windows,     // Windows の機能を直接使う。
	Null,        // 実機を使わない検査用の動作を選ぶ。
};

// 同じ資源を使う機能はまとめて選ぶ。各実装の初期化と終了はサブシステムが行う。
struct FPlatformServiceSelection
{
	// 音の再生と連続供給。Windows では再生デバイスと音データの保管も含む。
	EPlatformServiceProvider Audio = EPlatformServiceProvider::Unavailable;
	// キーボード、マウス、文字入力など。SDL のゲームパッドは独立して選ぶ。
	EPlatformServiceProvider Input = EPlatformServiceProvider::Unavailable;
	// 表示先の情報とウィンドウの操作。ウィンドウ本体の作成は含まない。
	EPlatformServiceProvider Window = EPlatformServiceProvider::Unavailable;
	// 動画の再生。Windows の動画は同じ実装の音声デバイスを使う。
	EPlatformServiceProvider Video = EPlatformServiceProvider::Unavailable;
};
