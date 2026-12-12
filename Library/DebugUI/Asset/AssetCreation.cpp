// SPDX-License-Identifier: MIT
#include "Library/DebugUI/Common/EditorCulture.h"
#include "AssetCreation.h"
#include "AssetTemplates.h"
#include "Library/Core/Interfaces/Platform/IPlatformFileSystem.h"

namespace
{
	// 別環境でも開けるよう、予約名や空の階層、末尾を省略される名前は受け付けない。
	bool IsValidName( const FString& Name )
	{
		if ( Name.IsEmpty() || Name.Contains( "/" ) || Name.Contains( "\\" ) || Name.StartsWith( "." ) || Name.EndsWith( "." ) || Name.TrimStartAndEnd() != Name )
		{
			return false;
		}
		for ( int32 Index = 0; Index < Name.Len(); ++Index )
		{
			const char C = Name[Index]; // UTF-8 の途中のバイトはそのまま許可する。
			if ( static_cast<uint8>( C ) < 32 || C == ':' || C == '*' || C == '?' || C == '"' || C == '<' || C == '>' || C == '|' )
			{
				return false;
			}
		}
		const int32 Dot = Name.Find( "." ); // 予約名は拡張子を付けても使用できない。
		const FString Stem = ( Dot == INDEX_NONE ? Name : Name.Left( Dot ) ).TrimEnd().ToUpper(); // 大文字小文字の違いも吸収する。
		if ( Stem == "CON" || Stem == "PRN" || Stem == "AUX" || Stem == "NUL" || Stem == "CONIN$" || Stem == "CONOUT$" )
		{
			return false;
		}
		if ( Stem.StartsWith( "COM" ) || Stem.StartsWith( "LPT" ) )
		{
			const FString Port = Stem.Mid( 3 ); // Windows の機器名には上付き数字も使われる。
			if ( ( Port.Len() == 1 && Port[0] >= '0' && Port[0] <= '9' ) || Port == "¹" || Port == "²" || Port == "³" )
			{
				return false;
			}
		}
		return true;
	}
}

FString NAssetCreation::SuggestPath( const FString& Root, EAssetBrowserKind Kind )
{
	FString Base; // 初回は種類別のフォルダーを提案する。
	switch ( Kind )
	{
	case EAssetBrowserKind::World: Base = "Worlds/NewWorld"; break;
	case EAssetBrowserKind::Effect: Base = "Effects/NewEffect"; break;
	case EAssetBrowserKind::SpriteSheet: Base = "Sprites/NewSpriteSheet"; break;
	case EAssetBrowserKind::ModelAnimation: Base = "Animations/NewAnimation"; break;
	case EAssetBrowserKind::Blackboard: Base = "AI/NewBlackboard"; break;
	case EAssetBrowserKind::StateMachine: Base = "AI/NewStateMachine"; break;
	case EAssetBrowserKind::BehaviorTree: Base = "AI/NewBehaviorTree"; break;
	default: return FString();
	}
	const auto& Files = NFileSystem::GetPlatformFileSystem(); // 作成時は改めて既存ファイルを保護する。
	const FString Extension = NDebugUI::GetAssetExtension( Kind ); // 一覧に登録された標準の形式。
	for ( int32 Number = 1; Number <= 1000; ++Number )
	{
		const FString Candidate = Number == 1 ? Base : Base + "_" + FString::FromInt( Number ); // 既存の名前は連番で避ける。
		const FString FullPath = Root / ( Candidate + Extension ); // 実際の保存先で比較する。
		if ( !Files.FileExists( FullPath ) && !Files.DirectoryExists( FullPath ) )
		{
			return Candidate;
		}
	}
	return FString();
}

bool NAssetCreation::CreateFolder( const FString& Root, const FString& Parent, const FString& Name, FString& OutFolder, FString& OutError )
{
	OutFolder.Empty();
	OutError.Empty();
	const auto& Files = NFileSystem::GetPlatformFileSystem(); // ブラウザで開いている Assets だけを起点にする。
	if ( Root.IsEmpty() || !Files.DirectoryExists( Root ) )
	{
		OutError = NEditorCulture::Text( "Assets がありません", "Missing Assets folder" );
		return false;
	}
	if ( !IsValidName( Name ) )
	{
		OutError = NEditorCulture::Text( "無効な名前です", "Invalid name" );
		return false;
	}
	if ( !Parent.IsEmpty() && ( !Parent.EndsWith( "/" ) || Parent.StartsWith( "/" ) || Parent.Contains( "//" ) ) )
	{
		OutError = NEditorCulture::Text( "無効な場所です", "Invalid location" );
		return false;
	}
	FString Directory = Root; // 画面を開いた後で親が消えたり、リンクに変わったりしていないか再確認する。
	for ( const FString& Part : Parent.ParseIntoArray( "/" ) )
	{
		if ( !IsValidName( Part ) || !Files.IsDirectDirectory( Directory / Part ) )
		{
			OutError = NEditorCulture::Text( "無効な場所です", "Invalid location" );
			return false;
		}
		Directory = Directory / Part;
	}
	const FString Target = Directory / Name; // 既存のファイルやフォルダーを置き換えない。
	if ( Files.FileExists( Target ) || Files.DirectoryExists( Target ) )
	{
		OutError = NEditorCulture::Text( "同名の項目があります", "Name in use" );
		return false;
	}
	if ( !Files.EnsureDirectory( Target ) || !Files.IsDirectDirectory( Target ) )
	{
		OutError = NEditorCulture::Text( "作成できません", "Creation failed" );
		return false;
	}
	OutFolder = Parent + Name + "/";
	return true;
}

bool NAssetCreation::Create( const FString& Root, EAssetBrowserKind Kind, const FString& RelativePath, FString& OutPath, FString& OutError )
{
	FString Path = RelativePath.Replace( "\\", "/" ); // 各階層を検証してからフォルダーを作る。
	OutPath.Empty();
	OutError.Empty();
	const auto& Files = NFileSystem::GetPlatformFileSystem(); // 現在のプロジェクト以外の保存先は探さない。
	if ( Root.IsEmpty() || !Files.DirectoryExists( Root ) )
	{
		OutError = NEditorCulture::Text( "Assets がありません", "Missing Assets folder" );
		return false;
	}
	const FString Extension = NDebugUI::GetAssetExtension( Kind ); // 選択した形式と入力された拡張子を照合する。
	const int32 Slash = Path.FindLast( "/" ); // 最後の階層がファイル名。
	if ( Path.IsEmpty() || Path.StartsWith( "/" ) || Path.EndsWith( "/" ) || Path.Contains( "//" ) )
	{
		OutError = NEditorCulture::Text( "相対パスを指定してください", "Relative path required" );
		return false;
	}
	if ( Path.FindLast( "." ) > Slash )
	{
		if ( !Path.EndsWith( Extension, ESearchCase::IgnoreCase ) )
		{
			OutError = NEditorCulture::Text( "拡張子が違います", "Wrong extension" );
			return false;
		}
		Path = Path.Left( Path.Len() - Extension.Len() );
	}
	const TArray<FString> Parts = Path.ParseIntoArray( "/", false ); // 同じ規則でフォルダー名と拡張子を除いた名前を調べる。
	if ( Parts.IsEmpty() || Path.EndsWith( "/" ) )
	{
		OutError = NEditorCulture::Text( "名前が必要です", "Name required" );
		return false;
	}
	for ( const FString& Name : Parts )
	{
		if ( !IsValidName( Name ) )
		{
			OutError = NEditorCulture::Text( "無効な名前です", "Invalid name" );
			return false;
		}
	}
	FString Text; // 有効な文書を準備できてからディスクに触れる。
	if ( Extension.IsEmpty() || !NAssetTemplates::Build( Kind, Text ) || Text.IsEmpty() )
	{
		OutError = NEditorCulture::Text( "未対応の形式です", "Unsupported type" );
		return false;
	}
	FString Parent = Root; // リンクを経由して別の場所に書き込まないよう一階層ずつ進む。
	for ( int32 Index = 0; Index + 1 < Parts.Num(); ++Index )
	{
		Parent = Parent / Parts[Index];
		if ( ( !Files.DirectoryExists( Parent ) && !Files.EnsureDirectory( Parent ) ) || !Files.IsDirectDirectory( Parent ) )
		{
			OutError = NEditorCulture::Text( "保存できないフォルダーです", "Invalid folder" );
			return false;
		}
	}
	Path += Extension;
	const FString Target = Root / Path; // 完成前のファイルは一覧の拡張子に一致させない。
	const FString Pending = Target + ".creating"; // 同じ名前で同時に作成しても書き込みを共有しない。
	if ( Files.FileExists( Target ) || Files.DirectoryExists( Target ) )
	{
		OutError = NEditorCulture::Text( "同名の項目があります", "Name in use" );
		return false;
	}
	if ( !Files.WriteNewText( Pending, Text ) )
	{
		OutError = NEditorCulture::Text( "書き込めません", "Cannot write file" );
		return false;
	}
	if ( !Files.RenameFile( Pending, Target ) )
	{
		Files.RemoveFile( Pending );
		OutError = NEditorCulture::Text( "作成できません", "Creation failed" );
		return false;
	}
	OutPath = Path;
	return true;
}
