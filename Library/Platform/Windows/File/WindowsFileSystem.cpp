// SPDX-License-Identifier: MIT
#include "Library/Core/Interfaces/Platform/IPlatformFileSystem.h"
#include "Library/Core/Log/Log.h"
#include "Library/Platform/System/FileSystemLog.h"
#include "Library/Platform/System/WindowsInclude.h"
#include <shlobj.h>
#pragma comment( lib, "shell32.lib" )
#pragma comment( lib, "ole32.lib" )

namespace
{
	// すべての操作で一時データを呼び出し元のスレッドに置き、起動直後から終了処理まで共有する。
	class CWindowsFileSystem final : public IPlatformFileSystem
	{
	public:
		// 指定先が存在するファイルなら真。属性を取得できなければ偽。
		bool FileExists( const FString& Path ) const override;
		// 指定先が存在するディレクトリなら真。属性を取得できなければ偽。
		bool DirectoryExists( const FString& Path ) const override;
		// 実行中のプログラムの絶対パス。取得できなければ空文字列。
		FString GetExecutablePath() const override;
		// 作業ディレクトリの絶対パス。取得できなければ空文字列。
		FString GetWorkingDirectory() const override;
		// 作業ディレクトリを基準に解決する。失敗時は元のパスを返す。
		FString GetFullPath( const FString& Path ) const override;
		// 親も含めて作成する。空のパスや作成の失敗は偽。
		bool EnsureDirectory( const FString& Path ) const override;
		// 別の場所を指すリンクを除くディレクトリなら真。属性を読めなければ偽。
		bool IsDirectDirectory( const FString& Path ) const override;
		// 指定したフォルダーの中を表示するか、ファイルを開かずに親フォルダーで選択する。
		bool ShowInFileManager( const FString& Path, bool bSelectFile ) const override;
		// 新規ファイルだけに UTF-8 本文を書く。同名の項目がある場合や書き込み失敗は偽。
		bool WriteNewText( const FString& Path, const FString& Text ) const override;
		// ワイルドカードに一致する直下の項目を順に渡す。該当なし、または通知先が空なら何もしない。
		void VisitDirectory( const FString& Directory, const FString& Pattern, const FEntryVisitor& Visit ) const override;
		// ファイルの大きさをバイト数で返す。取得失敗は -1。
		int64 GetFileSize( const FString& Path ) const override;
		// ファイルの更新日時を現地時刻に変換する。失敗時は OutTime を変更しない。
		bool GetLastWriteTime( const FString& Path, FFileTime& OutTime ) const override;
		// OS から取得した現地時刻を返す。
		FFileTime GetCurrentLocalTime() const override;
		// 移動先が存在する場合や移動できない場合は偽を返す。
		bool RenameFile( const FString& From, const FString& To ) const override;
		// 移動先の置き換えを許し、書き込みを終えてから戻る。移動失敗は偽。
		bool OverwriteFile( const FString& From, const FString& To ) const override;
		// 指定したファイルを削除する。存在しない場合や削除できない場合は偽。
		bool RemoveFile( const FString& Path ) const override;
	};

	// OS に渡す区切りを統一する。
	FString ToWindowsPath( const FString& Path )
	{
		return Path.Replace( "/", "\\" );
	}

	// OS が返した現地時刻をログと資産管理で共有する値に直す。
	FFileTime ToFileTime( const SYSTEMTIME& Time )
	{
		FFileTime Result; // OS 固有の表現を持ち出さない日時。
		Result.Year = Time.wYear;
		Result.Month = Time.wMonth;
		Result.Day = Time.wDay;
		Result.Hour = Time.wHour;
		Result.Minute = Time.wMinute;
		Result.Second = Time.wSecond;
		return Result;
	}

	bool CWindowsFileSystem::FileExists( const FString& Path ) const
	{
		const DWORD Attributes = GetFileAttributesW( Path.ToWide().GetData() ); // 存在と種類を同時に確認する。
		return Attributes != INVALID_FILE_ATTRIBUTES && ( Attributes & FILE_ATTRIBUTE_DIRECTORY ) == 0;
	}

	bool CWindowsFileSystem::DirectoryExists( const FString& Path ) const
	{
		const DWORD Attributes = GetFileAttributesW( Path.ToWide().GetData() ); // 存在と種類を同時に確認する。
		return Attributes != INVALID_FILE_ATTRIBUTES && ( Attributes & FILE_ATTRIBUTE_DIRECTORY ) != 0;
	}

	FString CWindowsFileSystem::GetExecutablePath() const
	{
		wchar_t Buffer[MAX_PATH] = {}; // OS から受け取るパス。
		const DWORD Length = GetModuleFileNameW( nullptr, Buffer, MAX_PATH ); // 終端を除くパスの長さ。
		if ( Length == 0 || Length >= MAX_PATH )
		{
			return FString();
		}
		return FString( Buffer );
	}

	FString CWindowsFileSystem::GetWorkingDirectory() const
	{
		wchar_t Buffer[MAX_PATH] = {}; // OS から受け取るパス。
		const DWORD Length = GetCurrentDirectoryW( MAX_PATH, Buffer ); // 終端を除くパスの長さ。
		if ( Length == 0 || Length >= MAX_PATH )
		{
			return FString();
		}
		return FString( Buffer );
	}

	FString CWindowsFileSystem::GetFullPath( const FString& Path ) const
	{
		wchar_t Buffer[MAX_PATH] = {}; // OS から受け取るパス。
		const DWORD Length = GetFullPathNameW( Path.ToWide().GetData(), MAX_PATH, Buffer, nullptr ); // 終端を除くパスの長さ。
		if ( Length == 0 || Length >= MAX_PATH )
		{
			return Path;
		}
		return FString( Buffer );
	}

	bool CWindowsFileSystem::EnsureDirectory( const FString& Path ) const
	{
		if ( Path.IsEmpty() )
		{
			return false;
		}

		// "A/B/C" なら A、A/B、A/B/C の順に作る
		const FString Normalized = ToWindowsPath( Path ); // 途中の階層を切り出す基準。
		for ( int32 i = 1; i <= Normalized.Len(); ++i )
		{
			if ( i != Normalized.Len() && Normalized[i] != '\\' )
			{
				continue;
			}

			const FString Partial = Normalized.Left( i ); // ここまでの階層を順に作る。
			// "C:" のようなドライブ名は作らない
			if ( Partial.Len() == 2 && Partial[1] == ':' )
			{
				continue;
			}
			if ( CreateDirectoryW( Partial.ToWide().GetData(), nullptr ) )
			{
				LOG( LogFileSystem, Verbose, "Created directory: %s", *Partial );
			}
			else if ( GetLastError() != ERROR_ALREADY_EXISTS )
			{
				LOG( LogFileSystem, Warning, "Failed to create directory %s (Windows error %lu)", *Partial, GetLastError() );
				return false;
			}
		}
		return true;
	}

	bool CWindowsFileSystem::IsDirectDirectory( const FString& Path ) const
	{
		WIN32_FIND_DATAW Entry{}; // クラウド同期用の属性と、別のパスへ転送するリンクとを区別する。
		HANDLE Search = FindFirstFileW( ToWindowsPath( Path ).ToWide().GetData(), &Entry ); // この階層の情報だけを取得する。
		if ( Search == INVALID_HANDLE_VALUE )
		{
			return false;
		}
		FindClose( Search );
		return ( Entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) != 0 && ( ( Entry.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT ) == 0 || !IsReparseTagNameSurrogate( Entry.dwReserved0 ) );
	}

	bool CWindowsFileSystem::ShowInFileManager( const FString& Path, bool bSelectFile ) const
	{
		if ( Path.IsEmpty() || !( bSelectFile ? FileExists( Path ) : DirectoryExists( Path ) ) )
		{
			return false;
		}
		const auto Native = ToWindowsPath( GetFullPath( Path ) ).ToWide(); // 区切りを統一し、日本語や空白を含むパスをそのまま渡す。
		const HRESULT Initialized = CoInitializeEx( nullptr, COINIT_APARTMENTTHREADED ); // 既に別の方式で COM を使っている場合はそのまま利用する。
		if ( FAILED( Initialized ) && Initialized != RPC_E_CHANGED_MODE )
		{
			return false;
		}
		bool bOpened = false; // 失敗はエディター側で通知する。
		if ( bSelectFile )
		{
			PIDLIST_ABSOLUTE Item = nullptr; // ファイルを識別する Windows の情報。関連付けられたアプリは起動しない。
			if ( SUCCEEDED( SHParseDisplayName( Native.GetData(), nullptr, &Item, 0, nullptr ) ) && Item )
			{
				bOpened = SUCCEEDED( SHOpenFolderAndSelectItems( Item, 0, nullptr, 0 ) );
				CoTaskMemFree( Item );
			}
		}
		else
		{
			SHELLEXECUTEINFOW Request{}; // フォルダー自体を開き、エラー時は OS のダイアログを出さない。
			Request.cbSize = sizeof( Request );
			Request.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
			Request.lpVerb = L"explore";
			Request.lpFile = Native.GetData();
			Request.nShow = SW_SHOWNORMAL;
			bOpened = ShellExecuteExW( &Request ) != FALSE;
		}
		if ( SUCCEEDED( Initialized ) )
		{
			CoUninitialize();
		}
		return bOpened;
	}

	bool CWindowsFileSystem::WriteNewText( const FString& Path, const FString& Text ) const
	{
		const auto Wide = Path.ToWide(); // ほかの書き込みが先に作った場合も既存の内容を保つ。
		HANDLE File = CreateFileW( Wide.GetData(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr ); // 新規作成したファイルだけを占有する。
		if ( File == INVALID_HANDLE_VALUE )
		{
			return false;
		}
		const DWORD Size = static_cast<DWORD>( Text.Len() ); // UTF-8 の終端を含まない長さ。
		DWORD Written = 0; // 容量不足による部分書き込みも失敗にする。
		const bool bComplete = WriteFile( File, *Text, Size, &Written, nullptr ) && Written == Size;
		if ( !CloseHandle( File ) || !bComplete )
		{
			DeleteFileW( Wide.GetData() );
			return false;
		}
		return true;
	}

	void CWindowsFileSystem::VisitDirectory( const FString& Directory, const FString& Pattern, const FEntryVisitor& Visit ) const
	{
		if ( !Visit )
		{
			return;
		}
		WIN32_FIND_DATAW Data; // 一回ごとの名前とファイル属性。
		HANDLE Handle = FindFirstFileW( ( ToWindowsPath( Directory ) / Pattern ).ToWide().GetData(), &Data ); // 今回の列挙だけで使用する。
		if ( Handle == INVALID_HANDLE_VALUE )
		{
			return;
		}
		do
		{
			Visit( FString( Data.cFileName ), ( Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) != 0 );
		}
		while ( FindNextFileW( Handle, &Data ) );
		FindClose( Handle );
	}

	int64 CWindowsFileSystem::GetFileSize( const FString& Path ) const
	{
		WIN32_FILE_ATTRIBUTE_DATA Data; // 指定した項目の属性。
		if ( !GetFileAttributesExW( Path.ToWide().GetData(), GetFileExInfoStandard, &Data ) || ( Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) != 0 )
		{
			return -1;
		}
		return ( static_cast<int64>( Data.nFileSizeHigh ) << 32 ) | static_cast<int64>( Data.nFileSizeLow );
	}

	bool CWindowsFileSystem::GetLastWriteTime( const FString& Path, FFileTime& OutTime ) const
	{
		WIN32_FILE_ATTRIBUTE_DATA Data; // 指定した項目の属性。
		if ( !GetFileAttributesExW( Path.ToWide().GetData(), GetFileExInfoStandard, &Data ) )
		{
			return false;
		}

		FILETIME Local; // 現地時刻に変換した更新日時。
		SYSTEMTIME System; // 年月日と時分秒に分けた更新日時。
		if ( !FileTimeToLocalFileTime( &Data.ftLastWriteTime, &Local ) || !FileTimeToSystemTime( &Local, &System ) )
		{
			return false;
		}

		OutTime = ToFileTime( System );
		return true;
	}

	FFileTime CWindowsFileSystem::GetCurrentLocalTime() const
	{
		SYSTEMTIME Time; // 現地の現在時刻。
		GetLocalTime( &Time );
		return ToFileTime( Time );
	}

	bool CWindowsFileSystem::RenameFile( const FString& From, const FString& To ) const
	{
		if ( MoveFileExW( From.ToWide().GetData(), To.ToWide().GetData(), 0 ) == 0 )
		{
			LOG( LogFileSystem, Warning, "Failed to rename %s -> %s (Windows error %lu)", *From, *To, GetLastError() );
			return false;
		}
		LOG( LogFileSystem, Verbose, "Renamed %s -> %s", *From, *To );
		return true;
	}

	bool CWindowsFileSystem::OverwriteFile( const FString& From, const FString& To ) const
	{
		if ( MoveFileExW( From.ToWide().GetData(), To.ToWide().GetData(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) == 0 )
		{
			LOG( LogFileSystem, Warning, "Failed to replace %s with %s (Windows error %lu)", *To, *From, GetLastError() );
			return false;
		}
		LOG( LogFileSystem, Verbose, "Replaced %s with %s", *To, *From );
		return true;
	}

	bool CWindowsFileSystem::RemoveFile( const FString& Path ) const
	{
		if ( DeleteFileW( Path.ToWide().GetData() ) == 0 )
		{
			LOG( LogFileSystem, Warning, "Failed to delete %s (Windows error %lu)", *Path, GetLastError() );
			return false;
		}
		LOG( LogFileSystem, Verbose, "Deleted %s", *Path );
		return true;
	}
}

const IPlatformFileSystem& NFileSystem::GetPlatformFileSystem()
{
	static constexpr CWindowsFileSystem Files; // 実行中に変更せず、終了時の破棄順にも依存しない。
	return Files;
}
