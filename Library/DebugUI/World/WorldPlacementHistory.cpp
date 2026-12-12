// SPDX-License-Identifier: MIT
#include "WorldPlacementHistory.h"

#include "Library/Core/Interfaces/Platform/IPlatformFileSystem.h"
#include "Library/Core/Time/PlatformTime.h"
#include "Library/Json/JsonObject.h"

namespace
{
	constexpr int32 MaxRecent = 20; // 最近使った項目を並べる上限。
	constexpr const char* SettingsFile = "Editor/Placement.json"; // ゲームの Saved からの相対パス。

	// 既存の項目は配列の中身まで調べる。未知の形式を初期値で上書きしない。
	bool ReadSettings( const FString& Path, NJson::CJsonObject& Config )
	{
		if ( !Config.LoadFromFile( Path ) || ( Config.HasKey( "ShowLabels" ) && !Config.Get( "ShowLabels" ).is_boolean() ) )
		{
			return false;
		}
		const auto& Root = Config.GetRoot(); // 確認中は元の JSON を変更しない。
		for ( const char* Field : { "Recent", "Favorites" } )
		{
			if ( !Root.contains( Field ) )
			{
				continue;
			}
			if ( !Root[Field].is_array() )
			{
				return false;
			}
			for ( const auto& Value : Root[Field] )
			{
				if ( !Value.is_string() )
				{
					return false;
				}
			}
		}
		return true;
	}

	// ファイル中の順番を保ち、重複した名前を除く。上限がゼロなら全件を扱う。
	void ReadNames( const NlohmannJson& Values, TArray<FString>& OutNames, int32 Limit )
	{
		for ( const auto& Value : Values )
		{
			const FString Name = Value.get<FString>(); // 設定の読み込み時に文字列であることを確認済み。
			if ( !Name.IsEmpty() )
			{
				OutNames.AddUnique( Name );
				if ( Limit > 0 && OutNames.Num() >= Limit )
				{
					break;
				}
			}
		}
	}

	// UTF-8 の名前を同じ順の JSON 配列へ移す。空の一覧も配列として残す。
	NlohmannJson WriteNames( const TArray<FString>& Names )
	{
		NlohmannJson Result = NlohmannJson::array(); // 文字列だけを保存する。
		for ( const FString& Name : Names )
		{
			Result.push_back( NJson::ToJsonString( Name ) );
		}
		return Result;
	}
}

void CWorldPlacementHistory::Load( const FString& AssetRoot )
{
	if ( LoadedRoot == AssetRoot )
	{
		return;
	}
	LoadedRoot = AssetRoot;
	SavedDirectory.Empty();
	Recent.Empty();
	Favorites.Empty();
	bShowLabels = true;
	const auto& Files = NFileSystem::GetPlatformFileSystem(); // 初回表示ではフォルダーもファイルも作らない。
	if ( LoadedRoot.IsEmpty() || !Files.DirectoryExists( LoadedRoot ) )
	{
		return;
	}
	SavedDirectory = Files.GetFullPath( LoadedRoot / "../Saved" );
	const FString Path = SavedDirectory / SettingsFile; // 設定はプロジェクト内で共有する。
	NJson::CJsonObject Config; // 壊れた内容を一部だけ反映しないよう、先に全体を検査する。
	if ( !Files.FileExists( Path ) || !ReadSettings( Path, Config ) )
	{
		return;
	}
	ReadNames( Config.Get( "Recent" ), Recent, MaxRecent );
	ReadNames( Config.Get( "Favorites" ), Favorites, 0 );
	if ( Config.HasKey( "ShowLabels" ) )
	{
		bShowLabels = Config.GetValue<bool>( "ShowLabels" );
	}
}

void CWorldPlacementHistory::Record( const FString& Key )
{
	if ( Key.IsEmpty() || ( !Recent.IsEmpty() && Recent[0] == Key ) )
	{
		return;
	}
	const FString Name = Key; // 履歴内の参照を渡されても削除後に使えるようにする。
	Recent.RemoveSingle( Name );
	Recent.Insert( Name, 0 );
	if ( Recent.Num() > MaxRecent )
	{
		Recent.RemoveAt( MaxRecent );
	}
	Save();
}

void CWorldPlacementHistory::ToggleFavorite( const FString& Key )
{
	if ( Key.IsEmpty() )
	{
		return;
	}
	if ( !Favorites.RemoveSingle( Key ) )
	{
		Favorites.Add( Key );
	}
	Save();
}

bool CWorldPlacementHistory::IsFavorite( const FString& Key ) const
{
	return Favorites.Contains( Key );
}

const TArray<FString>& CWorldPlacementHistory::GetRecent() const
{
	return Recent;
}

bool CWorldPlacementHistory::ShowLabels() const
{
	return bShowLabels;
}

void CWorldPlacementHistory::ToggleLabels()
{
	bShowLabels = !bShowLabels;
	Save();
}

void CWorldPlacementHistory::Save() const
{
	const auto& Files = NFileSystem::GetPlatformFileSystem(); // 設定を保存できなくてもメモリ上の変更は維持する。
	const FString EditorDirectory = SavedDirectory / "Editor"; // リンクを経由して別の場所へ書き込まない。
	if ( SavedDirectory.IsEmpty() || !Files.EnsureDirectory( SavedDirectory ) || !Files.IsDirectDirectory( SavedDirectory ) || !Files.EnsureDirectory( EditorDirectory ) || !Files.IsDirectDirectory( EditorDirectory ) )
	{
		return;
	}
	const FString Path = SavedDirectory / SettingsFile; // 既存ファイルのほかの設定は残す。
	const bool bExists = Files.FileExists( Path ); // 新規作成時は先に作られたファイルを置き換えない。
	NJson::CJsonObject Config; // 保存直前に内容を読み直して、未知の項目も保持する。
	if ( bExists && !ReadSettings( Path, Config ) )
	{
		return;
	}
	Config.Set( "Recent", WriteNames( Recent ) );
	Config.Set( "Favorites", WriteNames( Favorites ) );
	Config.Set( "ShowLabels", bShowLabels );
	const FString Pending = Path + FString::Printf( ".%lld.tmp", static_cast<long long>( NPlatformTime::GetTicks() ) ); // 同じ場所で書き終えたものだけを公開する。
	if ( !Files.WriteNewText( Pending, NJson::FromJsonString( Config.GetRoot().dump( 2 ) + '\n' ) ) )
	{
		return;
	}
	if ( !( bExists ? Files.OverwriteFile( Pending, Path ) : Files.RenameFile( Pending, Path ) ) )
	{
		Files.RemoveFile( Pending );
	}
}
