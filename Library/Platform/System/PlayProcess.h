// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Memory/UniquePtr.h"
#include "Library/Core/Types/TypeDefinition.h"

class FString;

namespace NPlayProcess
{
	// エディターから再生中のゲームへ渡す操作。
	enum class EAction : uint8
	{
		None, // 操作なし。
		Pause, // 更新を止める。
		Resume, // 更新を再開する。
		Step, // 一コマだけ進める。
		Stop // 再生を終える。
	};

	// 一回の再生に限り、起動元とゲームがそれぞれ自分の側の接続を所有する。
	class CSession final
	{
	public:
		// 起動元からは終了を知らせ、相手の終了を待たずに接続を解放する。
		~CSession();
		// 接続の所有者は複製できない。
		CSession( const CSession& ) = delete;
		CSession& operator=( const CSession& ) = delete;

		// 接続相手のプロセスが動いているかを待たずに調べる。
		bool IsRunning() const;
		// ゲームから最初の報告が届いたかを返す。
		bool IsReady() const;
		// ゲームが最後に報告した一時停止状態を返す。
		bool IsPaused() const;
		// ゲームが報告した失敗や、起動失敗・異常終了を返す。
		bool HasFailed() const;
		// 起動元のゲームスレッドから順に操作を積む。停止は全操作に優先する。
		void Send( EAction Action );
		// ゲームスレッドで一コマに一件受け取る。起動元の終了時にも Stop を返す。
		EAction Receive();
		// ゲームの初期化後と状態の変化時に、起動元へ結果を伝える。
		void Report( bool bPaused, bool bFailed = false );

	private:
		struct FShared; // 操作と結果を共有する領域。
		// 接続済みの共有領域と相手の生存確認用ハンドルを引き取る。
		CSession( FShared* InShared, void* InPeer, bool bInGame );

		friend FString LiveKey( const FString& Root, const CSession* Session );
		friend TUniquePtr<CSession> Launch( const FString& Exe, const FString& Root, const FString& Snapshot, bool bHeadless );
		friend TUniquePtr<CSession> Connect( const FString& Token, FString& OutSnapshot );

		FShared* Shared; // 両者が解放した時点で消える再生データ。
		void* Peer; // 相手のプロセス。終了確認だけに使う。
		bool bGame; // ゲーム側だけが操作を読み、実行結果を公開する。
	};

	// 再生したゲームだけに C++ の変更を送るための識別名。ゲーム自身は接続を省略する。
	FString LiveKey( const FString& Root, const CSession* Session = nullptr );
	// Root でゲームを起動し、未保存の内容を渡す。画面なしの検証も可能。起動失敗・未対応なら空。
	TUniquePtr<CSession> Launch( const FString& Exe, const FString& Root, const FString& Snapshot, bool bHeadless = false );
	// ゲーム起動時に一度だけ継承した接続を開く。不正な指定や未対応時は出力を変えず空を返す。
	TUniquePtr<CSession> Connect( const FString& Token, FString& OutSnapshot );
}
