// SPDX-License-Identifier: MIT
#include "GraphicsSettings.h"
#include "Library/Core/Time/PlatformTime.h"
#include "Library/Json/JsonObject.h"
#include "Library/Platform/System/FileSystem.h"

namespace
{
	constexpr const char* GraphicsKey = "Rendering.GraphicsAPI"; // プロジェクトの画面設定に保存する項目。
}

FString NGraphicsSettings::Read( const NJson::CJsonObject& Config )
{
	if ( Config.HasKey( "Rendering" ) && !Config.Get( "Rendering" ).is_object() )
	{
		return {};
	}
	if ( !Config.HasKey( GraphicsKey ) )
	{
		return "Auto";
	}
	return Config.Get( GraphicsKey ).is_string() ? Config.GetValue<FString>( GraphicsKey ) : FString();
}

bool NGraphicsSettings::Load( const FString& Path, FString& OutName )
{
	NJson::CJsonObject Config; // エディターの実行設定とは別に、対象プロジェクトを開く。
	if ( !Config.LoadFromFile( Path ) )
	{
		return false;
	}
	OutName = Read( Config );
	return !OutName.IsEmpty();
}

bool NGraphicsSettings::Save( const FString& Path, const FString& Name )
{
	FString Value = "Auto"; // 設定を保存するときに名前の表記を統一する。
	if ( !Name.Equals( Value, ESearchCase::IgnoreCase ) )
	{
		EPlatformBackend Backend; // 実行先が登録された名前だけを選べる。
		if ( !NBackendInfo::TryParse( Name, Backend ) || !NBackendSelection::IsAvailable( Backend ) )
		{
			return false;
		}
		Value = NBackendInfo::GetName( Backend );
	}
	NJson::CJsonObject Config; // メニューを開いた後に編集されたほかの項目も保持する。
	if ( !Config.LoadFromFile( Path ) || Read( Config ).IsEmpty() )
	{
		return false;
	}
	Config.Set( GraphicsKey, NJson::ToJsonString( Value ) );
	const FString Temporary = Path + FString::Printf( ".%lld.tmp", static_cast<long long>( NPlatformTime::GetTicks() ) ); // 同じ場所に書き終えてから置き換える。
	if ( NFileSystem::FileExists( Temporary ) )
	{
		return false;
	}
	if ( !Config.SaveToFile( Temporary ) || !NFileSystem::OverwriteFile( Temporary, Path ) )
	{
		NFileSystem::RemoveFile( Temporary );
		return false;
	}
	return true;
}
