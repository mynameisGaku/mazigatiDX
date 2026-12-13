// SPDX-License-Identifier: MIT
#include "GraphicsSettings.h"
#include "Library/Core/Render/RenderLook.h"
#include "Library/Core/Time/PlatformTime.h"
#include "Library/Json/JsonObject.h"
#include "Library/Platform/System/FileSystem.h"

namespace
{
	constexpr const char* GraphicsKey = "Rendering.GraphicsAPI"; // 起動時の描画 API。
	constexpr const char* LookKey = "Rendering.Look"; // DX12 の描画品質。

	// 読み込んだ設定から一項目を検査し、壊れた値なら空文字列を返す。
	using ReadSetting = FString ( * )( const NJson::CJsonObject& );

	// 項目がない場合に限って既定値を使う。親や項目の型が違うときは空文字列を返す。
	FString ReadName( const NJson::CJsonObject& Config, const char* Key, const char* Default )
	{
		if ( Config.HasKey( "Rendering" ) && !Config.Get( "Rendering" ).is_object() )
		{
			return {};
		}
		if ( !Config.HasKey( Key ) )
		{
			return Default;
		}
		return Config.Get( Key ).is_string() ? Config.GetValue<FString>( Key ) : FString();
	}

	// エディターの実行設定とは別に対象プロジェクトの設定を開く。読めない場合は値を返さない。
	bool LoadSetting( const FString& Path, FString& OutName, ReadSetting Read )
	{
		NJson::CJsonObject Config; // 指定ファイルの内容だけを参照する。
		OutName = Config.LoadFromFile( Path ) ? Read( Config ) : FString();
		return !OutName.IsEmpty();
	}

	// 保存対象が壊れている場合は元のファイルを保持する。他の項目は保存直前に読み直す。
	bool SaveSetting( const FString& Path, const char* Key, const FString& Value, ReadSetting Read )
	{
		NJson::CJsonObject Config; // メニューを開いた後に編集されたほかの項目も保持する。
		if ( !Config.LoadFromFile( Path ) || Read( Config ).IsEmpty() )
		{
			return false;
		}
		Config.Set( Key, NJson::ToJsonString( Value ) );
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
}

FString NGraphicsSettings::Read( const NJson::CJsonObject& Config )
{
	return ReadName( Config, GraphicsKey, "Auto" );
}

bool NGraphicsSettings::Load( const FString& Path, FString& OutName )
{
	return LoadSetting( Path, OutName, Read );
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
	return SaveSetting( Path, GraphicsKey, Value, Read );
}

FString NGraphicsSettings::ReadLook( const NJson::CJsonObject& Config )
{
	const FString Name = ReadName( Config, LookKey, NRenderLook::ToString( ERenderLook::Compat ) ); // 既存プロジェクトでは互換を維持する。
	ERenderLook Look; // 起動引数と同じ規則で名前を検査する。
	return NRenderLook::TryParse( *Name, Look ) ? FString( NRenderLook::ToString( Look ) ) : FString();
}

bool NGraphicsSettings::LoadLook( const FString& Path, FString& OutName )
{
	return LoadSetting( Path, OutName, ReadLook );
}

bool NGraphicsSettings::SaveLook( const FString& Path, const FString& Name )
{
	ERenderLook Look; // ファイルには大文字小文字を統一して書く。
	return NRenderLook::TryParse( *Name, Look ) && SaveSetting( Path, LookKey, NRenderLook::ToString( Look ), ReadLook );
}
