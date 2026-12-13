// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/LiveCoding/LiveModuleAPI.h"
#include "Library/Framework/LiveCoding/LiveModuleBuild.h"

// ゲームスレッド上で一種類のフレームを渡し、動作中の世代と数値状態を管理する。
template<typename TFrame>
class TLiveModuleHost final
{
public:
	// ホストを破棄する前にモジュールの終了処理を呼ぶ。
	~TLiveModuleHost() { Shutdown(); }
	// プロジェクトの C++ を別の世代にビルドする。保存監視は明示したときだけ行う。
	bool Compile( const FString& ProjectRoot, bool bWatch = false ) { return Build.Start( ProjectRoot, bWatch ); }
	// 読み込み済みの候補に所有権を移す。規約違反または移行失敗なら旧版と状態を保つ。
	bool TryAdopt( TUniquePtr<ILiveModule> Candidate );
	// 更新の先頭でだけ DLL を交換する。実行可能な世代がなければ偽。
	bool Tick( TFrame& Frame );
	// 監視を終え、実行中のコードを解放する。複数回呼んでもよい。
	void Shutdown();
	// 次のビルドを開始できない間は真。
	bool IsBuilding() const { return Build.IsBuilding(); }
	// 更新を呼び出せる世代があるかを返す。
	bool IsLoaded() const { return API != nullptr; }
	// 直近のビルドまたは反映が失敗したかを返す。
	bool HasFailed() const { return Build.HasFailed(); }
	// 反映に成功した回数を返す。
	int32 GetGeneration() const { return Generation; }
	// 最新のビルドのログファイルを返す。
	FString GetLogPath() const { return Build.GetLogPath(); }

private:
	using FAPI = TLiveModuleAPI<TFrame>; // このホストに合う関数表。
	// 終了処理を一度だけ行い、関数表の参照を外してから DLL を解放する。
	void ReleaseActive();

	CLiveModuleBuild Build; // 使用中の DLL と切り離したビルド処理。
	TUniquePtr<ILiveModule> Active; // 関数表の所有元。
	const FAPI* API = nullptr; // 読み込み中の DLL 内のアドレス。
	double Values[FAPI::Capacity]{}; // コードを差し替えても保持する状態。
	int32 Generation = 0; // 新しい世代を適用したときだけ進む番号。
};

#include "LiveModuleHost.inl"
