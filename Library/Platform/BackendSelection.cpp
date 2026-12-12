// SPDX-License-Identifier: MIT
#include "BackendSelection.h"
#include "Library/Core/Collection/Optional.h"
#include "Library/Platform/System/CommandLine.h"

namespace
{
	// 一つの起動先に必要な名前、ビルド条件と、組み合わせて使える OS 機能。
	struct FBackendEntry
	{
		EPlatformBackend Backend; // 各実装が生成条件に使う番号。
		const char* Name; // 設定とログに使う名前。
		bool bAvailable; // このビルドに含めた実装。
		FPlatformServiceSelection Services; // 音声、入力、ウィンドウ操作、動画の担当。
	};

	using EProvider = EPlatformServiceProvider;
	// 上から順に自動選択を試す。画面を作らない Null は明示指定でのみ使う。
	constexpr FBackendEntry Backends[] =
	{
		{ EPlatformBackend::DxLib, "DxLib", MAZIGATI_HAS_BACKEND_DXLIB != 0, { EProvider::DxLib, EProvider::DxLib, EProvider::DxLib, EProvider::DxLib } },
		{ EPlatformBackend::DX12, "DX12", MAZIGATI_HAS_BACKEND_DX12 != 0, { EProvider::Windows, EProvider::Windows, EProvider::Windows, EProvider::Windows } },
		{ EPlatformBackend::Null, "Null", MAZIGATI_HAS_BACKEND_NULL != 0, { EProvider::Null, EProvider::Null, EProvider::Null, EProvider::Null } }
	};

	// 未登録の値なら何も選ばない。
	const FBackendEntry* FindBackend( EPlatformBackend Backend )
	{
		for ( const auto& Entry : Backends )
		{
			if ( Entry.Backend == Backend )
			{
				return &Entry;
			}
		}
		return nullptr;
	}
}

const char* NBackendSelection::GetName( EPlatformBackend Backend )
{
	const auto* Entry = FindBackend( Backend ); // 未登録の名前をほかの実装と混同しない。
	return Entry ? Entry->Name : "";
}

bool NBackendSelection::TryParse( const FString& Name, EPlatformBackend& Out )
{
	for ( const auto& Entry : Backends )
	{
		if ( Name.Equals( Entry.Name, ESearchCase::IgnoreCase ) )
		{
			Out = Entry.Backend;
			return true;
		}
	}
	return false;
}

bool NBackendSelection::IsAvailable( EPlatformBackend Backend )
{
	const auto* Entry = FindBackend( Backend ); // 名前が既知でも組み込まれていない場合がある。
	return Entry && Entry->bAvailable;
}

TArray<EPlatformBackend> NBackendSelection::GetAvailable()
{
	TArray<EPlatformBackend> Result; // 呼び出し側が保持する一覧。
	for ( const auto& Entry : Backends )
	{
		if ( Entry.bAvailable )
		{
			Result.Add( Entry.Backend );
		}
	}
	return Result;
}

EPlatformBackend NBackendSelection::GetRequested( const FString& CommandLine )
{
	const auto Value = NCommandLine::GetValue( CommandLine, "backend" ); // 従来の引数単体を調べる窓口。
	EPlatformBackend Backend = EPlatformBackend::DxLib; // 不明な名前は従来の既定値に戻す。
	if ( Value.IsSet() )
	{
		TryParse( Value.GetValue(), Backend );
	}
	return Backend;
}

FPlatformServiceSelection NBackendSelection::GetServices()
{
	return GetServices( GetRequested() );
}

FPlatformServiceSelection NBackendSelection::GetServices( EPlatformBackend Backend )
{
	const auto* Entry = FindBackend( Backend ); // 未登録の構成ではサービスを起動しない。
	return Entry ? Entry->Services : FPlatformServiceSelection{};
}

bool NBackendSelection::IsNullRequested()
{
	return GetRequested() == EPlatformBackend::Null;
}

bool NBackendSelection::IsNullRequested( const FString& CommandLine )
{
	return GetRequested( CommandLine ) == EPlatformBackend::Null;
}
