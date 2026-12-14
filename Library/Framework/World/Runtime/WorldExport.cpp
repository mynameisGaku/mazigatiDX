// SPDX-License-Identifier: MIT
#include "WorldExport.h"

#include "Library/Core/Interfaces/Platform/IPlatformFileSystem.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Loading/AssetPathResolver.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/World/Definition/WorldValidate.h"
#include "Library/Framework/World/Runtime/WorldCapture.h"
#include "Library/Json/JsonHelpers.h"
#include "Library/Platform/System/FileSystem.h"
#include "Library/Platform/System/ProjectPaths.h"

bool NWorld::PublishInitialWorld( const FWorldDefinition& World )
{
	const FString Root = FProjectPaths::GetBuildProjectRoot(); // 配布されたゲームからアセットを上書きできないようにする。
	if ( Root.IsEmpty() || HasErrors( ValidateWorld( World, nullptr ) ) )
	{
		return false;
	}
	const auto& Files = NFileSystem::GetPlatformFileSystem(); // 編集側が開くときには必ず書き終えている。
	const FString Path = NFileSystem::GetExecutableDirectory() / ( NFileSystem::GetExecutableName() + ".initial.gxworld" ); // 構成ごとにゲームの隣に置く。
	const FString Pending = FProjectPaths( Root ).CreateIntermediateFile( NJson::FromJsonString( World.ToJson().dump( 2 ) + '\n' ) ); // 前の正常な生成物を壊さない。
	if ( Pending.IsEmpty() )
	{
		return false;
	}
	if ( !Files.OverwriteFile( Pending, Path ) )
	{
		Files.RemoveFile( Pending );
		return false;
	}
	return true;
}

bool NWorld::ExportWorld( const FString& AssetRoot, const FString& Path, const FWorldDefinition& World, FString& OutError )
{
	OutError.Empty();
	const auto& Files = NFileSystem::GetPlatformFileSystem(); // ファイル名は編集画面と共通の規則で検査する。
	const FString Relative = Path.Replace( "\\", "/" ); // エンジン組み込みの素材や絶対パスを許可しない。
	if ( AssetRoot.IsEmpty() || !Files.IsDirectDirectory( AssetRoot ) || Relative.StartsWith( "/" ) || Relative.Contains( "//" ) || !Relative.EndsWith( ".gxworld", ESearchCase::IgnoreCase ) )
	{
		OutError = "Assets からの相対名を .gxworld まで指定してください。";
		return false;
	}
	const auto Parts = Relative.ParseIntoArray( "/", false ); // 階層を作る前に、すべての名前を確認する。
	for ( const FString& Part : Parts )
	{
		if ( !CAssetPathResolver::IsValidName( Part ) )
		{
			OutError = "使用できない名前です。 " + Part;
			return false;
		}
	}
	if ( World.NextId == TNumericLimits<int32>::Max() )
	{
		OutError = "次の配置に使う番号を確保できません。";
		return false;
	}
	for ( const auto& Issue : ValidateWorld( World, nullptr, Relative ) )
	{
		if ( Issue.Severity == EWorldIssueSeverity::Error || Issue.Code == EWorldIssueCode::NextIdTooSmall )
		{
			OutError = Issue.ToDisplayString();
			return false;
		}
	}
	const FString Root = NFileSystem::GetFullPath( AssetRoot ).Replace( "\\", "/" ); // 既存の資産を置き換えない。
	FString Parent = Root; // フォルダーごとにリンクを確認する。
	for ( int32 Index = 0; Index + 1 < Parts.Num(); ++Index )
	{
		Parent = Parent / Parts[Index];
		if ( ( !Files.DirectoryExists( Parent ) && !Files.EnsureDirectory( Parent ) ) || !Files.IsDirectDirectory( Parent ) )
		{
			OutError = "保存できないフォルダーです。 " + Parent;
			return false;
		}
	}
	const FString Target = Root / Relative; // 完成したファイルだけをブラウザーに公開する。
	if ( Files.FileExists( Target ) || Files.DirectoryExists( Target ) )
	{
		OutError = "同名の項目があります。別名を指定してください。 " + Relative;
		return false;
	}
	const FString Text = NJson::FromJsonString( World.ToJson().dump( 2 ) + '\n' ); // 標準の .gxworld と同じ形式。
	const FProjectPaths Project( Root.Left( Root.FindLast( "/" ) ) ); // Assets の隣の Intermediate を使う。
	const FString Pending = Project.CreateIntermediateFile( Text ); // 別のプロセスが先に作成した場合も上書きしない。
	if ( Pending.IsEmpty() || !Files.RenameFile( Pending, Target ) )
	{
		if ( !Pending.IsEmpty() )
		{
			Files.RemoveFile( Pending );
		}
		OutError = "書き出せませんでした。 " + Relative;
		return false;
	}
	return true;
}

bool NWorld::ExportScene( const CScene& Scene, const FString& Path, FString& OutError )
{
	auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // このゲームが参照しているアセットのルートに合わせる。
	if ( !Assets )
	{
		OutError = "アセット管理が起動していません。";
		return false;
	}
	FWorldDefinition World; // シーンの所有物をファイル処理に持ち込まない。
	return CaptureScene( Scene, World, OutError ) && ExportWorld( Assets->GetRootDirectory(), Path, World, OutError );
}
