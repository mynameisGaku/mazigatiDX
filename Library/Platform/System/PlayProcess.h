// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Input/ViewportInput.h"
#include "Library/Core/Interfaces/Render/IViewportExchange.h"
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
		Capture, // ゲーム内の配置を別のワールドとして保存する。
		Stop, // 再生を終える。
		ShowCollision, // ゲーム内の物理の判定を表示する。
		HideCollision // 物理のデバッグ表示を解除する。
	};

	// 一回の再生に限り、起動元とゲームがそれぞれ自分の側の接続を所有する。
	class CSession final : public IViewportExchange
	{
	public:
		// 起動元からは終了を知らせ、相手の終了を待たずに接続を解放する。
		~CSession() override;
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
		// ゲームから直前の配置保存の結果を一件返す。保存失敗で再生を止めない。
		void ReportCapture( bool bSaved, const FString& Message );
		// 起動元で保存された相対名または失敗理由を受け取る。未着なら出力を変えず偽。
		bool ReadCapture( bool& bSaved, FString& Message );

		// ゲームの主画面を起動元に表示する指定かを返す。
		bool IsViewport() const;
		// ゲーム側が最後に反映したカメラの操作対象を返す。
		bool IsObserver() const;
		// 自由カメラへの切り替えが完了したことを起動元に返す。
		void ReportObserver( bool bObserver );
		// 表示領域を基準にした入力を順に送る。満杯なら送らずに偽を返す。
		bool SendInput( const FViewportInput& Input );
		// まだ受け取っていない入力を取り出す。空のときは出力を変更しない。
		bool ReadInput( FViewportInput& Out );
		// 送信側だけが一度だけ画像を公開できる。
		bool PublishImages( const uint64* Handles, int32 Width, int32 Height ) override;
		// 起動したゲームからだけ共有画像の識別子を複製する。
		bool OpenImages( uint64* OutHandles, int32& Width, int32& Height ) override;
		// 表示中でも公開中でもない番号を選ぶ。満杯なら負数。
		int32 BeginWrite() override;
		// 書き込みの済んだ画像だけを最新として公開する。
		void FinishWrite( int32 Slot ) override;
		// 前の番号を返却し、代わりの画像がなければ保持する。
		int32 AcquireLatest( int32 Previous ) override;
		// 受信・送信のどちらでも失敗を相手に伝える。
		void ReportImageError() override;

	private:
		struct FShared; // 操作と結果を共有する領域。
		// 接続済みの共有領域と相手の生存確認用ハンドルを引き取る。
		CSession( FShared* InShared, void* InPeer, bool bInGame );

		friend FString LiveKey( const FString& Root, const CSession* Session );
		friend TUniquePtr<CSession> Launch( const FString& Exe, const FString& Root, const FString& Snapshot, bool bHeadless, const char* ViewportBackend );
		friend TUniquePtr<CSession> Connect( const FString& Token, FString& OutSnapshot );

		FShared* Shared; // 両者が解放した時点で消える再生データ。
		void* Peer; // 相手のプロセス。終了確認だけに使う。
		bool bGame; // ゲーム側だけが操作を読み、実行結果を公開する。
	};

	// 再生したゲームだけに C++ の変更を送るための識別名。ゲーム自身は接続を省略する。
	FString LiveKey( const FString& Root, const CSession* Session = nullptr );
	// Root でゲームを起動し、未保存の内容を渡す。画面なしの検証も可能。起動失敗・未対応なら空。
	TUniquePtr<CSession> Launch( const FString& Exe, const FString& Root, const FString& Snapshot, bool bHeadless = false, const char* ViewportBackend = nullptr );
	// ゲーム起動時に一度だけ継承した接続を開く。不正な指定や未対応時は出力を変えず空を返す。
	TUniquePtr<CSession> Connect( const FString& Token, FString& OutSnapshot );
}
