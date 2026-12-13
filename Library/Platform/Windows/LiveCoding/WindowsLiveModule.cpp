// SPDX-License-Identifier: MIT
#include "WindowsLiveModule.h"

#include "Library/Core/Collection/String.h"
#include "Library/Platform/System/WindowsInclude.h"

namespace
{
	// ドライブまたは共有名から始まる絶対パスだけを、引用符付きの引数として受け付ける。
	bool IsAbsoluteArgument( const FString& Path )
	{
		if ( Path.Len() < 3 || !Path.IsValidUtf8() )
		{
			return false;
		}
		for ( int32 Index = 0; Index < Path.Len(); ++Index )
		{
			if ( static_cast<uint8>( Path[Index] ) < 32 || Path[Index] == '"' )
			{
				return false;
			}
		}
		const bool bDrive = ( Path[0] >= 'A' && Path[0] <= 'Z' ) || ( Path[0] >= 'a' && Path[0] <= 'z' ); // ドライブ指定は英字に限る。
		return ( bDrive && Path[1] == ':' && ( Path[2] == '\\' || Path[2] == '/' ) ) || Path.StartsWith( "\\\\" ) || Path.StartsWith( "//" );
	}

	// 終端の逆斜線で引用符がエスケープされないよう、閉じ引用符の直前の分だけ二重にする。
	FString QuotePath( const FString& Path )
	{
		FString Result = "\"" + Path; // Windows の引数として渡す文字列。
		for ( int32 Index = Path.Len() - 1; Index >= 0 && Path[Index] == '\\'; --Index )
		{
			Result += "\\";
		}
		return Result + "\"";
	}
}

bool CWindowsLiveModule::IsIDECompileShortcutDown()
{
	// ゲームやエディター自身に入力が来るときは、それぞれの通常の入力処理に任せる。
	if ( !( GetAsyncKeyState( VK_F11 ) & 0x8000 ) || !( GetAsyncKeyState( VK_CONTROL ) & 0x8000 ) || !( GetAsyncKeyState( VK_MENU ) & 0x8000 ) )
	{
		return false;
	}
	DWORD ProcessId = 0; // 手前のウィンドウを持つプロセス。
	if ( !GetWindowThreadProcessId( GetForegroundWindow(), &ProcessId ) || !ProcessId || ProcessId == GetCurrentProcessId() )
	{
		return false;
	}
	HANDLE Process = OpenProcess( PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId ); // 実行ファイル名の照合にだけ使う。
	if ( !Process )
	{
		return false;
	}
	wchar_t Path[1024]; // 開発ツールの実行ファイルの絶対パス。
	DWORD Length = static_cast<DWORD>( sizeof( Path ) / sizeof( Path[0] ) ); // 終端を含む書き込み先の文字数。
	const bool bFound = QueryFullProcessImageNameW( Process, 0, Path, &Length ) != FALSE; // 読めなければ反応しない。
	CloseHandle( Process );
	if ( !bFound )
	{
		return false;
	}
	const wchar_t* Separator = wcsrchr( Path, L'\\' ); // 最後の区切りより後だけを比較する。
	const wchar_t* Name = Separator ? Separator + 1 : Path; // フォルダー名で誤判定しない。
	return _wcsicmp( Name, L"devenv.exe" ) == 0 || _wcsicmp( Name, L"Code.exe" ) == 0 || _wcsicmp( Name, L"rider64.exe" ) == 0 || _wcsicmp( Name, L"clion64.exe" ) == 0;
}

// OS が読み取りを完了するまで、通知先のアドレスを固定する。
struct CWindowsLiveModule::FWatchState
{
	HANDLE Folder = INVALID_HANDLE_VALUE; // 読み取り対象のフォルダー。
	OVERLAPPED Request{}; // 一度に一つだけ発行する読み取り要求。
	alignas( DWORD ) uint8 Buffer[16384]{}; // 相対ファイル名を含む変更記録。
	bool bPending = false; // 停止時に完了を確認する必要があるか。

	// ゲーム中は待たない。解放時だけキャンセル処理の完了を確認する。
	~FWatchState()
	{
		if ( bPending )
		{
			CancelIoEx( Folder, &Request );
			DWORD Bytes = 0; // 完了の確認だけが必要。
			GetOverlappedResult( Folder, &Request, &Bytes, TRUE );
		}
		if ( Request.hEvent )
		{
			CloseHandle( Request.hEvent );
		}
		if ( Folder != INVALID_HANDLE_VALUE )
		{
			CloseHandle( Folder );
		}
	}

	// 一時ファイルからの置き換えも含めて監視する。開始に失敗したときは偽。
	bool Submit()
	{
		constexpr DWORD Changes = FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE; // フォルダーの作成自体では再ビルドしない。
		const HANDLE Event = Request.hEvent; // 要求ごとに同じイベントを使う。
		Request = {};
		Request.hEvent = Event;
		ResetEvent( Event );
		bPending = ReadDirectoryChangesW( Folder, Buffer, sizeof( Buffer ), TRUE, Changes, nullptr, &Request, nullptr ) != FALSE;
		return bPending;
	}

	// 一つの通知に複数の変更が入る。あふれたときは保存を見落とさないよう再検査する。
	bool Matches( DWORD Bytes, FSourceFilter Filter ) const
	{
		if ( !Filter || Bytes == 0 )
		{
			return true;
		}
		for ( DWORD Offset = 0; Offset < Bytes; )
		{
			const auto* Change = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>( Buffer + Offset ); // OS が返した一件。
			TArray<wchar_t> Path; // ファイル名には終端が含まれない。
			Path.Append( Change->FileName, static_cast<int32>( Change->FileNameLength / sizeof( wchar_t ) ) );
			Path.Add( 0 );
			if ( Filter( FString( Path.GetData() ).Replace( "\\", "/" ) ) )
			{
				return true;
			}
			if ( !Change->NextEntryOffset )
			{
				break;
			}
			Offset += Change->NextEntryOffset;
		}
		return false;
	}
};

CWindowsLiveModule::CWindowsLiveModule() = default;

CWindowsLiveModule::~CWindowsLiveModule()
{
	if ( Process )
	{
		CloseHandle( Process );
	}
	Unload();
}

bool CWindowsLiveModule::StartBuild( const FString& ScriptPath, const FString& ProjectRoot, const FString& OutputDirectory, const FString* GameExecutable )
{
	if ( Process || !IsAbsoluteArgument( ScriptPath ) || !IsAbsoluteArgument( ProjectRoot ) || !IsAbsoluteArgument( OutputDirectory ) || ( GameExecutable && !IsAbsoluteArgument( *GameExecutable ) ) )
	{
		LastErrorCode = Process ? ERROR_BUSY : ERROR_BAD_PATHNAME;
		return false;
	}
	wchar_t SystemPath[MAX_PATH]{}; // 環境変数やカレントディレクトリに頼らずシステムの PowerShell を指定する。
	const UINT Length = GetSystemDirectoryW( SystemPath, MAX_PATH ); // 終端を除く文字数。
	if ( Length == 0 || Length >= MAX_PATH )
	{
		LastErrorCode = Length == 0 ? GetLastError() : ERROR_INSUFFICIENT_BUFFER;
		return false;
	}
	const FString Shell = FString( SystemPath ) + "\\WindowsPowerShell\\v1.0\\powershell.exe"; // 実行ファイルの絶対パス。
	FString Command = QuotePath( Shell ) + " -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File " + QuotePath( ScriptPath ) + " -ProjectRoot " + QuotePath( ProjectRoot ) + " -OutputDirectory " + QuotePath( OutputDirectory ); // スクリプトとパスを個別の引数にする。
	if ( GameExecutable )
	{
		Command += " -GameExecutable " + QuotePath( *GameExecutable );
	}
	TArray<wchar_t> Buffer = Command.ToWide(); // CreateProcessW はコマンド行を書き換える。
	SECURITY_ATTRIBUTES Security{ sizeof( SECURITY_ATTRIBUTES ), nullptr, TRUE }; // 標準入出力用のハンドルだけを引き継ぐ。
	const FString LogPath = OutputDirectory / "Build.log"; // 世代ごとのビルド診断。
	HANDLE Output = CreateFileW( LogPath.ToWide().GetData(), GENERIC_WRITE, FILE_SHARE_READ, &Security, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr ); // 通常の出力とエラーを一つにまとめる。
	if ( Output == INVALID_HANDLE_VALUE )
	{
		LastErrorCode = GetLastError();
		return false;
	}
	HANDLE Input = CreateFileW( L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr ); // 子プロセスはユーザーの入力を待たない。
	if ( Input == INVALID_HANDLE_VALUE )
	{
		LastErrorCode = GetLastError();
		CloseHandle( Output );
		return false;
	}

	STARTUPINFOEXW Startup{}; // 他のスレッドが開いたハンドルを子プロセスに渡さない。
	Startup.StartupInfo.cb = sizeof( Startup );
	Startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
	Startup.StartupInfo.wShowWindow = SW_HIDE;
	Startup.StartupInfo.hStdInput = Input;
	Startup.StartupInfo.hStdOutput = Output;
	Startup.StartupInfo.hStdError = Output;
	HANDLE Allowed[] = { Input, Output }; // 継承を許可する二つのハンドル。
	SIZE_T Bytes = 0; // Windows が必要とする属性リストのサイズ。
	InitializeProcThreadAttributeList( nullptr, 1, 0, &Bytes );
	TArray<uint8> Storage; // プロセス作成が済むまで属性を保持する。
	Storage.AddUninitialized( static_cast<int32>( Bytes ) );
	Startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>( Storage.GetData() );
	if ( Bytes && InitializeProcThreadAttributeList( Startup.lpAttributeList, 1, 0, &Bytes ) )
	{
		PROCESS_INFORMATION Child{}; // 起動後は終了を調べるハンドルだけを残す。
		const DWORD Flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS; // ユーザーの編集画面を優先する。
		if ( UpdateProcThreadAttribute( Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, Allowed, sizeof( Allowed ), nullptr, nullptr ) && CreateProcessW( Shell.ToWide().GetData(), Buffer.GetData(), nullptr, nullptr, TRUE, Flags, nullptr, ProjectRoot.ToWide().GetData(), &Startup.StartupInfo, &Child ) )
		{
			Process = Child.hProcess;
			LastErrorCode = 0;
			CloseHandle( Child.hThread );
		}
		else
		{
			LastErrorCode = GetLastError();
		}
		DeleteProcThreadAttributeList( Startup.lpAttributeList );
	}
	else
	{
		LastErrorCode = GetLastError();
	}
	CloseHandle( Input );
	CloseHandle( Output );
	return Process != nullptr;
}

bool CWindowsLiveModule::PollBuild( bool& bSuccess )
{
	bSuccess = false;
	if ( !Process )
	{
		return false;
	}
	const DWORD Status = WaitForSingleObject( Process, 0 ); // 描画を止めず、終了の有無だけを確認する。
	if ( Status == WAIT_TIMEOUT )
	{
		return false;
	}
	DWORD ExitCode = 0; // PowerShell が返したビルド結果。
	const bool bRead = Status == WAIT_OBJECT_0 && GetExitCodeProcess( Process, &ExitCode ); // 終了コードと取得失敗を区別する。
	LastErrorCode = bRead ? 0 : GetLastError();
	bSuccess = bRead && ExitCode == 0;
	CloseHandle( Process );
	Process = nullptr;
	return true;
}

bool CWindowsLiveModule::Load( const FString& AbsoluteDllPath )
{
	if ( Module || !IsAbsoluteArgument( AbsoluteDllPath ) )
	{
		LastErrorCode = Module ? ERROR_BUSY : ERROR_BAD_PATHNAME;
		return false;
	}
	const FString NativePath = AbsoluteDllPath.Replace( "/", "\\" ); // DLL の読み込みには Windows 形式のパスを使う。
	Module = LoadLibraryExW( NativePath.ToWide().GetData(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32 );
	LastErrorCode = Module ? 0 : GetLastError();
	return Module != nullptr;
}

void* CWindowsLiveModule::FindExport( const char* Name ) const
{
	return Module && Name && Name[0] ? reinterpret_cast<void*>( GetProcAddress( static_cast<HMODULE>( Module ), Name ) ) : nullptr;
}

void CWindowsLiveModule::Unload()
{
	if ( Module )
	{
		FreeLibrary( static_cast<HMODULE>( Module ) );
		Module = nullptr;
	}
}

bool CWindowsLiveModule::Watch( const FString& Directory )
{
	if ( Watcher || !IsAbsoluteArgument( Directory ) )
	{
		LastErrorCode = Watcher ? ERROR_BUSY : ERROR_BAD_PATHNAME;
		return false;
	}
	const FString NativePath = Directory.Replace( "/", "\\" ); // 監視先は Windows 形式の絶対パス。
	auto Next = MakeUnique<FWatchState>(); // 成功したときだけ所有権を移す。
	Next->Folder = CreateFileW( NativePath.ToWide().GetData(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr );
	if ( Next->Folder == INVALID_HANDLE_VALUE )
	{
		LastErrorCode = GetLastError();
		return false;
	}
	Next->Request.hEvent = CreateEventW( nullptr, TRUE, FALSE, nullptr );
	if ( !Next->Request.hEvent || !Next->Submit() )
	{
		LastErrorCode = GetLastError();
		return false;
	}
	Watcher = MoveTemp( Next );
	LastErrorCode = 0;
	return true;
}

bool CWindowsLiveModule::PollChange( FSourceFilter Filter )
{
	if ( !Watcher )
	{
		return false;
	}
	DWORD Bytes = 0; // 完了した読み取りの有効なバイト数。
	if ( !GetOverlappedResult( Watcher->Folder, &Watcher->Request, &Bytes, FALSE ) )
	{
		const DWORD Error = GetLastError(); // 処理中なら次のフレームで再確認する。
		if ( Error == ERROR_IO_INCOMPLETE )
		{
			return false;
		}
		if ( Error != ERROR_NOTIFY_ENUM_DIR )
		{
			LastErrorCode = Error;
			Watcher.Reset();
			return false;
		}
		Bytes = 0;
	}
	Watcher->bPending = false;
	const bool bChanged = Watcher->Matches( Bytes, Filter ); // 次を要求する前に結果を読み取る。
	if ( !Watcher->Submit() )
	{
		LastErrorCode = GetLastError();
		Watcher.Reset();
	}
	return bChanged;
}
