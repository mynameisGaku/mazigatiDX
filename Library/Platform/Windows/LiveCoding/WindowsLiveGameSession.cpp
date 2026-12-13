// SPDX-License-Identifier: MIT
#include "WindowsLiveGameSession.h"

#include "Library/Core/Collection/String.h"
#include "Library/Platform/System/WindowsInclude.h"

// 同じプロジェクトで同時に受け付ける手動コンパイルは一つ。状態の変更で結果の公開順を守る。
struct CWindowsLiveGameSession::FShared
{
	enum : LONG
	{
		Closed = 0, // 受付前またはゲーム終了後。
		Ready, // 次の要求を受け付ける。
		Requested, // エディターが要求した。
		Accepted, // ゲームが要求を引き取り、ログの番号をまだ伝えていない。
		Building, // この要求のログの番号を読める。
		Finished // この要求に対する結果が確定した。
	};
	volatile LONG State; // 両プロセスで状態を一回の操作で変更する。
	DWORD GameProcessId; // 受付開始後は変わらないゲームのプロセス番号。
	volatile LONG Result; // 成功した世代番号。失敗時は -1。
	volatile LONG64 BuildId; // このプロジェクトのログを特定する番号。
};

bool CWindowsLiveGameSession::Open( const FString& ProjectRoot, bool bGame, bool* bGameFound )
{
	if ( Mapping || ProjectRoot.IsEmpty() )
	{
		return false;
	}
	FString Path = ProjectRoot.Replace( "\\", "/" ).ToLower(); // Assets/.. と実行ファイルからの参照で末尾をそろえる。
	while ( Path.EndsWith( "/" ) )
	{
		Path = Path.LeftChop( 1 );
	}
	const FString Name = FString::Printf( "Local\\MazigatiLive2-%08x-%08x", GetTypeHash( Path ), GetTypeHash( Path + "/Source" ) ); // 他のゲームへの要求と区別する。
	const auto Wide = Name.ToWide(); // 呼び出しの間は名前の領域を保持する。
	Mapping = bGame ? CreateFileMappingW( INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof( FShared ), Wide.GetData() ) : OpenFileMappingW( FILE_MAP_WRITE, FALSE, Wide.GetData() );
	const DWORD Error = GetLastError(); // 既存の受付先での失敗と、ゲームを起動していない場合を区別する。
	if ( !bGame && bGameFound )
	{
		*bGameFound = Mapping || Error != ERROR_FILE_NOT_FOUND;
	}
	if ( !Mapping || ( bGame && Error == ERROR_ALREADY_EXISTS ) )
	{
		return false;
	}
	Shared = static_cast<FShared*>( MapViewOfFile( Mapping, FILE_MAP_WRITE, 0, 0, sizeof( FShared ) ) );
	if ( !Shared )
	{
		return false;
	}
	bOwner = bGame;
	if ( bOwner )
	{
		Shared->GameProcessId = GetCurrentProcessId();
		InterlockedExchange( &Shared->State, FShared::Ready );
		return true;
	}
	const auto SlotName = ( Name + "-Client" ).ToWide(); // エディターが閉じるまで同名の要求を拒否する。
	RequestSlot = CreateEventW( nullptr, TRUE, FALSE, SlotName.GetData() );
	if ( !RequestSlot || GetLastError() == ERROR_ALREADY_EXISTS )
	{
		return false;
	}
	LONG State = InterlockedCompareExchange( &Shared->State, 0, 0 ); // 前の要求元が異常終了していれば、その状態を置き換える。
	if ( State == FShared::Closed )
	{
		return false;
	}
	GameProcess = OpenProcess( SYNCHRONIZE, FALSE, Shared->GameProcessId );
	if ( !GameProcess || WaitForSingleObject( GameProcess, 0 ) != WAIT_TIMEOUT )
	{
		return false;
	}
	while ( State != FShared::Closed )
	{
		const LONG Previous = InterlockedCompareExchange( &Shared->State, FShared::Requested, State ); // 終了したゲームの受付を再開させない。
		if ( Previous == State )
		{
			bRequested = true;
			return true;
		}
		State = Previous;
	}
	return false;
}

CWindowsLiveGameSession::~CWindowsLiveGameSession()
{
	if ( Shared )
	{
		if ( bOwner )
		{
			InterlockedExchange( &Shared->State, FShared::Closed );
		}
		else if ( bRequested )
		{
			LONG State = InterlockedCompareExchange( &Shared->State, 0, 0 ); // ゲームの終了を取り消さずに自分の要求だけを解除する。
			while ( State != FShared::Closed && State != FShared::Ready )
			{
				const LONG Previous = InterlockedCompareExchange( &Shared->State, FShared::Ready, State ); // 先に応答した場合だけ再試行する。
				if ( Previous == State )
				{
					break;
				}
				State = Previous;
			}
		}
		UnmapViewOfFile( Shared );
	}
	if ( Mapping )
	{
		CloseHandle( Mapping );
	}
	if ( GameProcess )
	{
		CloseHandle( GameProcess );
	}
	if ( RequestSlot )
	{
		CloseHandle( RequestSlot );
	}
}

bool CWindowsLiveGameSession::TakeRequest()
{
	return bOwner && InterlockedCompareExchange( &Shared->State, FShared::Accepted, FShared::Requested ) == FShared::Requested;
}

void CWindowsLiveGameSession::Report( int64 BuildId, int32 Result )
{
	const LONG State = InterlockedCompareExchange( &Shared->State, 0, 0 ); // 保存による別のビルドで、返信済みの結果を上書きしない。
	if ( bOwner && ( State == FShared::Accepted || State == FShared::Building ) )
	{
		InterlockedExchange64( &Shared->BuildId, BuildId );
		if ( Result != 0 )
		{
			InterlockedExchange( &Shared->Result, Result );
		}
		InterlockedCompareExchange( &Shared->State, Result == 0 ? FShared::Building : FShared::Finished, State );
	}
}

bool CWindowsLiveGameSession::Poll( int64& BuildId, int32& Result )
{
	const LONG State = InterlockedCompareExchange( &Shared->State, 0, 0 ); // ゲームが確定した後でだけ成功・失敗を読む。
	BuildId = State == FShared::Building || State == FShared::Finished ? InterlockedCompareExchange64( &Shared->BuildId, 0, 0 ) : 0;
	Result = State == FShared::Finished ? InterlockedCompareExchange( &Shared->Result, 0, 0 ) : 0;
	if ( State == FShared::Closed || ( !Result && GameProcess && WaitForSingleObject( GameProcess, 0 ) != WAIT_TIMEOUT ) )
	{
		Result = -1;
	}
	return Result != 0;
}
