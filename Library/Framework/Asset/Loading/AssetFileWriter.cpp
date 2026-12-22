// SPDX-License-Identifier: MIT
#include "AssetFileWriter.h"

#include "Library/Core/File/File.h"
#include "Library/Core/Interfaces/Platform/IPlatformFileSystem.h"
#include "Library/Core/Time/PlatformTime.h"
#include "Library/Json/JsonObject.h"
#include "Library/Platform/System/FileSystem.h"
#include "Library/Platform/System/ProjectPaths.h"

namespace
{
	// 空の一時ファイルを新しく作る。作れなければ空を返す。
	FString CreatePending( const FString& FullPath, const FString& RootDirectory, bool bBesideTarget )
	{
		if ( !bBesideTarget )
		{
			return RootDirectory.IsEmpty() ? FString() : FProjectPaths( NFileSystem::GetFullPath( RootDirectory / ".." ) ).CreateIntermediateFile( FString() );
		}
		const FString Path = FullPath + FString::Printf( ".%lld.tmp", static_cast<long long>( NPlatformTime::GetTicks() ) ); // アセットの一覧に出ない拡張子にする。
		return NFileSystem::GetPlatformFileSystem().WriteNewText( Path, FString() ) ? Path : FString();
	}

	// Write が一時ファイルを書き終えた場合だけ、保存先と置き換える。
	template <typename WriteType>
	bool ReplaceFile( const FString& FullPath, const FString& RootDirectory, const WriteType& Write )
	{
		if ( FullPath.IsEmpty() )
		{
			return false;
		}
		// Assets が別のドライブを指すリンクだと Intermediate から移せないので、保存先の隣でも試す。
		for ( const bool bBesideTarget : { false, true } )
		{
			const FString Pending = CreatePending( FullPath, RootDirectory, bBesideTarget );
			if ( Pending.IsEmpty() )
			{
				continue;
			}
			if ( Write( Pending ) && NFileSystem::OverwriteFile( Pending, FullPath ) )
			{
				return true;
			}
			NFileSystem::RemoveFile( Pending );
		}
		return false;
	}
}

bool NAssetFileWriter::SaveJson( const NJson::CJsonObject& Document, const FString& FullPath, const FString& RootDirectory )
{
	return ReplaceFile( FullPath, RootDirectory, [&Document]( const FString& Pending )
	{
		return Document.SaveToFile( Pending );
	} );
}

bool NAssetFileWriter::SaveBytes( const void* Data, usize Size, const FString& FullPath, const FString& RootDirectory )
{
	return ReplaceFile( FullPath, RootDirectory, [Data, Size]( const FString& Pending )
	{
		return NFile::WriteAllBytes( Pending, Data, Size );
	} );
}
