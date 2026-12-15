// SPDX-License-Identifier: MIT
#include "PlayProcess.h"
#include "Library/Core/Render/RenderLook.h"
#include "Library/Platform/BackendSelection.h"
#include "Library/Platform/System/CommandLine.h"
#include "Library/Core/Collection/String.h"
#include "Library/Core/Memory/Memory.h"

#if defined( _WIN32 )
#include "Library/Platform/System/WindowsInclude.h"

namespace
{
	constexpr DWORD PlaySignature = 0x33505847; // 共有領域の形式と版。
	constexpr LONG QueueSize = 1024; // ゲームの読み込み中も連続したコマ送りを順に保持する。
	constexpr LONG InputCount = 128; // 入力は描画と別の速度で処理する。
	constexpr LONG Ready = 1; // 初期化の結果を受け取った。
	constexpr LONG Paused = 2; // ゲームの更新が止まっている。
	constexpr LONG Failed = 4; // 初期化か実行に失敗した。

	// 相手が書き終えた最新の値を読み、その値に対応するデータも参照可能にする。
	LONG ReadShared( volatile LONG& Value )
	{
		return InterlockedCompareExchange( &Value, 0, 0 );
	}

	// 起動元が渡した二つのハンドル以外は継承させない。成功時は子の終了を確認するハンドルを返す。
	HANDLE StartGame( const FString& Exe, const FString& Root, HANDLE Mapping, HANDLE Parent, bool bHeadless, const char* ViewportBackend )
	{
		SIZE_T Bytes = 0; // 起動に使う属性の必要量。
		InitializeProcThreadAttributeList( nullptr, 1, 0, &Bytes );
		TArray<uint8> Storage; // 起動処理が終わるまで属性を保持する。
		Storage.AddUninitialized( static_cast<int32>( Bytes ) );
		STARTUPINFOEXW Startup{}; // シェルを通さず実行ファイルを直接指定する。
		Startup.StartupInfo.cb = sizeof( Startup );
		Startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>( Storage.GetData() );
		if ( !Bytes || !InitializeProcThreadAttributeList( Startup.lpAttributeList, 1, 0, &Bytes ) )
		{
			return nullptr;
		}
		if ( bHeadless || ViewportBackend )
		{
			Startup.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
			Startup.StartupInfo.wShowWindow = SW_HIDE;
		}
		HANDLE Allowed[] = { Mapping, Parent }; // 無名の共有領域と起動元の生存確認用。
		FString Args = ViewportBackend ? FString::Printf( " --play-viewport --backend=%s", bHeadless ? "null" : ViewportBackend ) : FString( bHeadless ? " --backend=null" : "" ); // 中央に表示する場合は編集側と同じ描画実装を使う。
		if ( !ViewportBackend && !bHeadless )
		{
			const auto Backend = NBackendSelection::GetRequested(); // 別ウィンドウではゲーム側が自動選択のときだけ編集側に合わせる。
			if ( Backend != EPlatformBackend::Null )
			{
				Args += FString::Printf( " --backend-default=%s", NBackendSelection::GetName( Backend ) );
			}
		}
		if ( const auto Look = NCommandLine::GetValue( "dx12-look" ); !bHeadless && Look.IsSet() )
		{
			ERenderLook Mode = ERenderLook::Compat; // 明示した見た目は再生時にも優先する。入力そのものは渡さない。
			NRenderLook::TryParse( *Look.GetValue(), Mode );
			Args += FString::Printf( " --dx12-look=%s", NRenderLook::ToString( Mode ) );
		}
		const FString Command = FString::Printf( "\"%s\" --play-session=%llu%s", *Exe, static_cast<unsigned long long>( reinterpret_cast<uintptr>( Mapping ) ), *Args ); // ワールドの内容はコマンド行に含めない。
		auto Buffer = Command.ToWide(); // CreateProcessW が書き換えられる文字列。
		PROCESS_INFORMATION Child{}; // 起動失敗時は空のまま。
		const bool bStarted = UpdateProcThreadAttribute( Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, Allowed, sizeof( Allowed ), nullptr, nullptr ) && CreateProcessW( Exe.ToWide().GetData(), Buffer.GetData(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, Root.ToWide().GetData(), &Startup.StartupInfo, &Child ); // 渡されたゲームだけを起動する。
		DeleteProcThreadAttributeList( Startup.lpAttributeList );
		if ( !bStarted )
		{
			return nullptr;
		}
		CloseHandle( Child.hThread );
		return Child.hProcess;
	}
}

// 頭部の直後にワールドの UTF-8 文字列が続く。操作は起動元だけが書き、ゲームだけが取り出す。
struct NPlayProcess::CSession::FShared
{
	DWORD Signature; // 形式の一致を検査する。
	int32 Size; // 終端を除く文字列のバイト数。
	HANDLE Parent; // ゲームへ継承したプロセスのハンドル。
	DWORD ParentId; // 起動元の取り違えを検出する。
	volatile LONG Status; // ゲームが最後に報告した状態。
	volatile LONG Stop; // 停止は操作の順番待ちをしない。負値は操作の入れ過ぎ。
	volatile LONG Read; // 次に読み出す位置。
	volatile LONG Write; // 次に書き込む位置。
	LONG Viewport; // 起動後に変更しない表示方式。
	volatile LONG Observer; // ゲームが反映した操作対象。
	volatile LONG InputRead; // 次の入力の読み出し位置。
	volatile LONG InputWrite; // 次の入力の書き込み位置。
	FViewportInput Inputs[InputCount]; // キーの短い押下と解放を別々に渡す。
	uint64 Handles[SlotCount]; // ゲーム側で作成した無名の画像の識別子。
	int32 Width; // ゲームの表示幅。
	int32 Height; // ゲームの表示高さ。
	volatile LONG ImagesReady; // 全ての画像を複製可能なら 1。
	volatile LONG ImageError; // 初期化後の共有失敗も検出する。
	volatile LONG Published; // 未取得の最新番号に 1 を足した値。0 は未公開。
	volatile LONG InUse[SlotCount]; // 書き込み、公開待ち、表示のどれかに使用中なら 1。
	volatile LONG CaptureResult; // 0 は未着、1 は成功、負値は保存失敗。送信中の要求は一件に限る。
	int32 CaptureSize; // 文字列のバイト数。終端文字に依存しない。
	char CaptureMessage[1024]; // 保存した相対名か、失敗した理由の UTF-8 文字列。
	EAction Actions[QueueSize]; // 順に読み書きし、末尾に達したら先頭に戻る。
};
#endif

namespace NPlayProcess
{
	CSession::CSession( FShared* InShared, void* InPeer, bool bInGame ) : Shared( InShared ), Peer( InPeer ), bGame( bInGame )
	{
	}

	CSession::~CSession()
	{
#if defined( _WIN32 )
		if ( !bGame )
		{
			Send( EAction::Stop );
		}
		UnmapViewOfFile( Shared );
		CloseHandle( Peer );
#endif
	}

	bool CSession::IsRunning() const
	{
#if defined( _WIN32 )
		return WaitForSingleObject( Peer, 0 ) == WAIT_TIMEOUT;
#else
		return false;
#endif
	}

	bool CSession::IsReady() const
	{
#if defined( _WIN32 )
		return ( ReadShared( Shared->Status ) & Ready ) != 0;
#else
		return false;
#endif
	}

	bool CSession::IsPaused() const
	{
#if defined( _WIN32 )
		return ( ReadShared( Shared->Status ) & Paused ) != 0;
#else
		return false;
#endif
	}

	bool CSession::HasFailed() const
	{
#if defined( _WIN32 )
		if ( !bGame && !IsRunning() )
		{
			DWORD Code = 0; // ゲーム本体が初期化の途中で終了した場合も失敗として扱う。
			if ( !GetExitCodeProcess( Peer, &Code ) || Code != 0 || ( !IsReady() && !ReadShared( Shared->Stop ) ) )
			{
				return true;
			}
		}
		return ( ReadShared( Shared->Status ) & Failed ) != 0 || ReadShared( Shared->Stop ) < 0 || ReadShared( Shared->ImageError ) != 0;
#else
		return true;
#endif
	}

	void CSession::Send( EAction Action )
	{
#if defined( _WIN32 )
		if ( bGame || Action == EAction::None || ReadShared( Shared->Stop ) )
		{
			return;
		}
		if ( Action == EAction::Stop )
		{
			InterlockedExchange( &Shared->Stop, 1 );
			return;
		}
		const LONG Write = ReadShared( Shared->Write ); // ゲームが読み終えた場所だけを再利用する。
		const LONG Next = ( Write + 1 ) % QueueSize; // 末尾の一つ先は先頭。
		if ( Next == ReadShared( Shared->Read ) )
		{
			// 未処理の操作を上書きせず、再生を停止して失敗を知らせる。
			InterlockedExchange( &Shared->Stop, -1 );
			return;
		}
		Shared->Actions[Write] = Action;
		InterlockedExchange( &Shared->Write, Next );
#endif
	}

	EAction CSession::Receive()
	{
#if defined( _WIN32 )
		if ( !bGame )
		{
			return EAction::None;
		}
		if ( ReadShared( Shared->Stop ) || !IsRunning() )
		{
			return EAction::Stop;
		}
		const LONG Read = ReadShared( Shared->Read ); // 起動元が書き終えたものだけ読む。
		if ( Read != ReadShared( Shared->Write ) )
		{
			const EAction Action = Shared->Actions[Read]; // 取り出してから場所を空ける。
			InterlockedExchange( &Shared->Read, ( Read + 1 ) % QueueSize );
			return Action;
		}
#endif
		return EAction::None;
	}

	void CSession::Report( bool bPaused, bool bFailed )
	{
#if defined( _WIN32 )
		if ( bGame )
		{
			const LONG Failure = bFailed ? Failed : ( ReadShared( Shared->Status ) & Failed ); // 失敗後の終了処理で結果を消さない。
			InterlockedExchange( &Shared->Status, Ready | ( bPaused ? Paused : 0 ) | Failure );
		}
#endif
	}

	void CSession::ReportCapture( bool bSaved, const FString& Message )
	{
#if defined( _WIN32 )
		if ( bGame && !ReadShared( Shared->CaptureResult ) )
		{
			// 長すぎる理由はゲームのログに残し、文字の途中で切れた内容は渡さない。
			const bool bFits = Message.Len() > 0 && Message.Len() <= static_cast<int32>( sizeof( Shared->CaptureMessage ) ); // 共有領域の内側だけに書き込む。
			Shared->CaptureSize = bFits ? Message.Len() : 0;
			FMemory::Memcpy( Shared->CaptureMessage, *Message, static_cast<usize>( Shared->CaptureSize ) );
			InterlockedExchange( &Shared->CaptureResult, bSaved && bFits ? 1 : -1 );
		}
#endif
	}

	bool CSession::ReadCapture( bool& bSaved, FString& Message )
	{
#if defined( _WIN32 )
		const LONG Result = bGame ? 0 : ReadShared( Shared->CaptureResult ); // 受信側だけがコピーを終えた時点で領域を解放する。
		if ( Result )
		{
			const int32 Size = Shared->CaptureSize; // 相手側から渡された長さも範囲を検査する。
			const bool bValid = Size > 0 && Size <= static_cast<int32>( sizeof( Shared->CaptureMessage ) ); // 不正な応答は保存失敗扱いにする。
			Message = bValid ? FString( Shared->CaptureMessage, Size ) : FString();
			bSaved = bValid && Result == 1;
			InterlockedExchange( &Shared->CaptureResult, 0 );
			return true;
		}
#endif
		return false;
	}

	bool CSession::IsViewport() const
	{
#if defined( _WIN32 )
		return Shared->Viewport != 0;
#else
		return false;
#endif
	}

	bool CSession::IsObserver() const
	{
#if defined( _WIN32 )
		return IsViewport() && ReadShared( Shared->Observer ) != 0;
#else
		return false;
#endif
	}

	void CSession::ReportObserver( bool bObserver )
	{
#if defined( _WIN32 )
		if ( bGame && IsViewport() )
		{
			InterlockedExchange( &Shared->Observer, bObserver ? 1 : 0 );
		}
#endif
	}

	bool CSession::SendInput( const FViewportInput& Input )
	{
#if defined( _WIN32 )
		if ( !bGame && IsViewport() && !ReadShared( Shared->Stop ) )
		{
			const LONG Index = ReadShared( Shared->InputWrite ); // 単一の書き手が次の位置を決める。
			const LONG Next = ( Index + 1 ) % InputCount; // 一つ空けて未読を上書きしない。
			if ( Next != ReadShared( Shared->InputRead ) )
			{
				Shared->Inputs[Index] = Input;
				InterlockedExchange( &Shared->InputWrite, Next );
				return true;
			}
		}
#endif
		return false;
	}

	bool CSession::ReadInput( FViewportInput& Out )
	{
#if defined( _WIN32 )
		if ( bGame && IsViewport() )
		{
			const LONG Index = ReadShared( Shared->InputRead ); // 送り手が公開済みの範囲だけ読む。
			if ( Index != ReadShared( Shared->InputWrite ) )
			{
				Out = Shared->Inputs[Index];
				InterlockedExchange( &Shared->InputRead, ( Index + 1 ) % InputCount );
				return true;
			}
		}
#endif
		return false;
	}

	bool CSession::PublishImages( const uint64* Handles, int32 Width, int32 Height )
	{
#if defined( _WIN32 )
		if ( bGame && IsViewport() && Handles && Width > 0 && Height > 0 && !ReadShared( Shared->ImagesReady ) )
		{
			for ( int32 Index = 0; Index < SlotCount; ++Index )
			{
				if ( !Handles[Index] )
				{
					return false;
				}
				Shared->Handles[Index] = Handles[Index];
			}
			Shared->Width = Width;
			Shared->Height = Height;
			InterlockedExchange( &Shared->ImagesReady, 1 );
			return true;
		}
#endif
		return false;
	}

	bool CSession::OpenImages( uint64* OutHandles, int32& Width, int32& Height )
	{
#if defined( _WIN32 )
		if ( !bGame && IsViewport() && OutHandles && ReadShared( Shared->ImagesReady ) && !ReadShared( Shared->Stop ) )
		{
			HANDLE Copies[SlotCount] = {}; // 全て取得するまではこの関数が所有する。
			for ( int32 Index = 0; Index < SlotCount; ++Index )
			{
				if ( !DuplicateHandle( Peer, reinterpret_cast<HANDLE>( Shared->Handles[Index] ), GetCurrentProcess(), &Copies[Index], 0, FALSE, DUPLICATE_SAME_ACCESS ) )
				{
					for ( int32 Opened = 0; Opened < Index; ++Opened )
					{
						CloseHandle( Copies[Opened] );
					}
					ReportImageError();
					return false;
				}
			}
			for ( int32 Index = 0; Index < SlotCount; ++Index )
			{
				OutHandles[Index] = reinterpret_cast<uintptr>( Copies[Index] );
			}
			Width = Shared->Width;
			Height = Shared->Height;
			return true;
		}
#endif
		return false;
	}

	int32 CSession::BeginWrite()
	{
#if defined( _WIN32 )
		if ( bGame && ReadShared( Shared->ImagesReady ) && !ReadShared( Shared->Stop ) )
		{
			for ( int32 Slot = 0; Slot < SlotCount; ++Slot )
			{
				if ( InterlockedCompareExchange( &Shared->InUse[Slot], 1, 0 ) == 0 )
				{
					return Slot;
				}
			}
		}
#endif
		return -1;
	}

	void CSession::FinishWrite( int32 Slot )
	{
#if defined( _WIN32 )
		if ( bGame && Slot >= 0 && Slot < SlotCount )
		{
			// 公開と取得は同じ値を交換するため、表示側が取得した画像は送り手に戻らない。
			const LONG Prior = InterlockedExchange( &Shared->Published, Slot + 1 ); // 未表示の画像は次回再利用できる。
			if ( Prior > 0 && Prior <= SlotCount && Prior != Slot + 1 )
			{
				InterlockedExchange( &Shared->InUse[Prior - 1], 0 );
			}
		}
#endif
	}

	int32 CSession::AcquireLatest( int32 Previous )
	{
#if defined( _WIN32 )
		if ( !bGame && IsViewport() )
		{
			const LONG Image = InterlockedExchange( &Shared->Published, 0 ); // 受け取った画像は次の交換まで保護する。
			if ( Image > 0 && Image <= SlotCount )
			{
				if ( Previous >= 0 && Previous < SlotCount && Previous != Image - 1 )
				{
					InterlockedExchange( &Shared->InUse[Previous], 0 );
				}
				return Image - 1;
			}
		}
#endif
		return Previous;
	}

	void CSession::ReportImageError()
	{
#if defined( _WIN32 )
		InterlockedExchange( &Shared->ImageError, 1 );
#endif
	}

	FString LiveKey( const FString& Root, const CSession* Session )
	{
#if defined( _WIN32 )
		const DWORD Id = Session && !Session->bGame ? GetProcessId( Session->Peer ) : GetCurrentProcessId(); // 同じプロジェクトの別の実行と区別する。
		return Root / FString::Printf( "Play-%lu", Id );
#else
		return {};
#endif
	}

	TUniquePtr<CSession> Launch( const FString& Exe, const FString& Root, const FString& Snapshot, bool bHeadless, const char* ViewportBackend )
	{
#if defined( _WIN32 )
		if ( ViewportBackend && ( !*ViewportBackend || FString( ViewportBackend ).Contains( " " ) || FString( ViewportBackend ).Contains( "\"" ) ) )
		{
			return nullptr;
		}
		if ( Exe.IsEmpty() || Exe.Contains( "\"" ) || Root.IsEmpty() || Snapshot.IsEmpty() )
		{
			return nullptr;
		}
		using FShared = CSession::FShared;
		SECURITY_ATTRIBUTES Access{ sizeof( SECURITY_ATTRIBUTES ), nullptr, TRUE }; // この起動で子に渡せるハンドルを作る。
		const DWORD Bytes = static_cast<DWORD>( sizeof( FShared ) + Snapshot.Len() ); // 共有するのは頭部と指定された内容だけ。
		HANDLE Mapping = CreateFileMappingW( INVALID_HANDLE_VALUE, &Access, PAGE_READWRITE, 0, Bytes, nullptr ); // 初期値が全てゼロの無名領域。
		if ( !Mapping )
		{
			return nullptr;
		}
		auto* Shared = static_cast<FShared*>( MapViewOfFile( Mapping, FILE_MAP_WRITE, 0, 0, Bytes ) ); // 接続の終了まで映しておく。
		HANDLE Child = nullptr; // この呼び出しから起動した相手だけを保持する。
		if ( Shared )
		{
			Shared->Signature = PlaySignature;
			Shared->Viewport = ViewportBackend ? 1 : 0;
			Shared->Size = Snapshot.Len();
			Shared->ParentId = GetCurrentProcessId();
			const HANDLE Parent = OpenProcess( SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, TRUE, Shared->ParentId ); // 解放時は手元で開いた値だけを使う。
			if ( Parent )
			{
				Shared->Parent = Parent;
				FMemory::Memcpy( Shared + 1, *Snapshot, static_cast<usize>( Snapshot.Len() ) );
				Child = StartGame( Exe, Root, Mapping, Parent, bHeadless, ViewportBackend );
				CloseHandle( Parent );
			}
		}
		CloseHandle( Mapping );
		if ( Child )
		{
			return TUniquePtr<CSession>( new CSession( Shared, Child, false ) );
		}
		if ( Shared )
		{
			UnmapViewOfFile( Shared );
		}
#endif
		return nullptr;
	}

	TUniquePtr<CSession> Connect( const FString& Token, FString& OutSnapshot )
	{
#if defined( _WIN32 )
		using FShared = CSession::FShared;
		const int64 Number = Token.TryParseInt().Get( 0 ); // 継承時に起動元と同じ値になるハンドル。
		if ( Number <= 0 || Token != FString::FromInt( Number ) )
		{
			return nullptr;
		}
		HANDLE Mapping = reinterpret_cast<HANDLE>( static_cast<uintptr>( Number ) ); // 外部の名前やプロセス番号からは開かない。
		DWORD Flags = 0; // 継承されたものだけを対象にする。
		if ( !GetHandleInformation( Mapping, &Flags ) || !( Flags & HANDLE_FLAG_INHERIT ) )
		{
			return nullptr;
		}
		auto* Shared = static_cast<FShared*>( MapViewOfFile( Mapping, FILE_MAP_WRITE, 0, 0, 0 ) ); // 全体の範囲を検査してから文字列を読む。
		if ( !Shared )
		{
			return nullptr;
		}
		MEMORY_BASIC_INFORMATION Region{}; // 共有領域を超える長さや別形式のデータは受け付けない。
		if ( !VirtualQuery( Shared, &Region, sizeof( Region ) ) || Region.RegionSize < sizeof( FShared ) || Shared->Signature != PlaySignature || Shared->Size <= 0 || static_cast<usize>( Shared->Size ) > Region.RegionSize - sizeof( FShared ) || !Shared->ParentId || GetProcessId( Shared->Parent ) != Shared->ParentId )
		{
			UnmapViewOfFile( Shared );
			return nullptr;
		}
		CloseHandle( Mapping );
		SetHandleInformation( Shared->Parent, HANDLE_FLAG_INHERIT, 0 );
		OutSnapshot = FString( reinterpret_cast<const char*>( Shared + 1 ), Shared->Size );
		return TUniquePtr<CSession>( new CSession( Shared, Shared->Parent, true ) );
#endif
		return nullptr;
	}
}
