// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/LiveCoding/LiveModuleHost.h"
#include "Source/Catalog/SampleScene.h"
#include "Source/LiveCoding/GameModuleFrame.h"

// モジュールの差し替えを、惑星と月の軌道で確認する。位置はシーン、速度と経過時間は DLL が管理する。
class CLiveCodingSample : public CSampleScene
{
protected:
	// 開発ツリーの Samples を探し、起動引数で指定された場合だけビルドする。
	void OnEnter() override;
	// 一覧に戻る時点で監視と DLL の実行を終了する。
	void OnExit() override;
	// DLL の出力が有効な場合のみ速度を変え、角度の続きを更新する。
	void OnSampleTick( float32 DeltaTime ) override;
	// 更新結果と、ビルド中や失敗時も継続している軌道を描く。
	void OnSampleDraw( FImmediateDraw& Screen ) override;

private:
	// すでにビルド中の場合や開発用ソースがない場合は開始しない。
	void CompileModule();

	TLiveModuleHost<FGameModuleFrame> LiveModule; // 専用 DLL と差し替え時に引き継ぐ状態。
	FString ProjectRoot; // DLL 用ソースがある Samples の絶対パス。
	FGameModuleFrame LiveFrame; // 最後に受理した速度と経過時間。
	float32 PlanetAngle = 0.0f; // 太陽を中心とした惑星の角度（度）。
	float32 MoonAngle = 0.0f; // 惑星に対する月の相対角度（度）。
	bool bStartFailed = false; // コンパイラーを起動できなかった場合に表示する。
	bool bInvalidFrame = false; // 値を受理しなかった場合に表示する。
};
