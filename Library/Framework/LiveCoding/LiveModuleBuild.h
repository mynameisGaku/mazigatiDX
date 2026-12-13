// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/String.h"
#include "Library/Core/Interfaces/Platform/ILiveModule.h"
#include "Library/Core/Memory/UniquePtr.h"

// C++ のビルドとファイル監視を管理し、完成した DLL の所有権を呼び出し元に渡す。
class CLiveModuleBuild final
{
public:
	// 明示したプロジェクトでビルドを開始する。処理中なら次を受け付けない。
	bool Start( const FString& ProjectRoot, bool bWatch );
	// 変更通知とビルドの終了を調べる。完了時に真を返し、失敗時の出力は空にする。
	bool Poll( TUniquePtr<ILiveModule>& Result );
	// 反映結果を記録し、失敗時はログの場所を残す。
	void Report( bool bSuccess, int32 Generation );
	// 監視と終了待ちを打ち切る。起動済みのビルドは独立した出力先で終了できる。
	void Shutdown();
	// 処理中の世代があるかを返す。
	bool IsBuilding() const { return !!Process; }
	// 直近の開始または適用に失敗したかを返す。
	bool HasFailed() const { return bFailed; }
	// 直近のビルドの診断先。開始前は空。
	FString GetLogPath() const;

private:
	// 設定済みのルートで、新しい世代のビルドを一つ開始する。
	bool Launch();
	// 連続した保存をまとめ、ビルド中の変更も次の一回に反映する。
	void PollChanges();

	FString Root; // 対象プロジェクトの絶対パス。
	FString Directory; // 一世代専用の出力先。
	TUniquePtr<ILiveModule> Process; // 完成後にその DLL を読み込むビルド。
	TUniquePtr<ILiveModule> Watcher; // 保存監視を明示したときだけ保持する。
	int64 LastChange = 0; // 未処理の変更が最後に届いた時刻。0 は待機なし。
	bool bFailed = false; // 開始、ビルドまたは反映の失敗。
};
