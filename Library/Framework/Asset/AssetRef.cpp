// SPDX-License-Identifier: MIT
#include "AssetRef.h"

#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "AssetRef.inl"

// 実体は解決済みのファイル名を持つ。同じプロジェクトを別の場所でも開けるよう素材のルートを取り除く。
FString NAssetRef::MakeReferencePath( const FString& File )
{
	const FString Path = File.Replace( "\\", "/" ); // 文字の大小はファイル名のまま残す。
	if ( auto* Assets = GetAppSubsystem<CAssetSubsystem>() )
	{
		const auto Prefix = []( const FString& Directory ) // 区切りを含めて比較し、隣の同名フォルダーを誤認しない。
		{
			const FString Root = Directory.Replace( "\\", "/" ); // 設定によって末尾に区切りを含む。
			return Root.EndsWith( "/" ) ? Root : Root + "/";
		};
		const FString Game = Prefix( Assets->GetRootDirectory() ); // ゲーム固有の Assets。
		if ( Path.StartsWith( Game, ESearchCase::IgnoreCase ) )
		{
			return Path.RightChop( Game.Len() );
		}
		const FString Engine = Prefix( Assets->GetEngineContentDirectory() ); // 共有素材の参照先。
		if ( Path.StartsWith( Engine, ESearchCase::IgnoreCase ) )
		{
			return "Engine:/" + Path.RightChop( Engine.Len() );
		}
	}
	return Path;
}

// エディターが選択を許す型と読み込み関数を対応させる。
template TSharedPtr<CModel> NAssetRef::Load<CModel>( const FString&, CAssetSubsystem* );
template FString NAssetRef::GetPath<CModel>( const TSharedPtr<CModel>& );
template TSharedPtr<CTexture> NAssetRef::Load<CTexture>( const FString&, CAssetSubsystem* );
template FString NAssetRef::GetPath<CTexture>( const TSharedPtr<CTexture>& );
template TSharedPtr<CSound> NAssetRef::Load<CSound>( const FString&, CAssetSubsystem* );
template FString NAssetRef::GetPath<CSound>( const TSharedPtr<CSound>& );
template TSharedPtr<CSpriteSheet> NAssetRef::Load<CSpriteSheet>( const FString&, CAssetSubsystem* );
template FString NAssetRef::GetPath<CSpriteSheet>( const TSharedPtr<CSpriteSheet>& );
template TSharedPtr<CModelAnimationAsset> NAssetRef::Load<CModelAnimationAsset>( const FString&, CAssetSubsystem* );
template FString NAssetRef::GetPath<CModelAnimationAsset>( const TSharedPtr<CModelAnimationAsset>& );
template TSharedPtr<CWorldAsset> NAssetRef::Load<CWorldAsset>( const FString&, CAssetSubsystem* );
template FString NAssetRef::GetPath<CWorldAsset>( const TSharedPtr<CWorldAsset>& );
template TSharedPtr<CEffectAsset> NAssetRef::Load<CEffectAsset>( const FString&, CAssetSubsystem* );
template FString NAssetRef::GetPath<CEffectAsset>( const TSharedPtr<CEffectAsset>& );
template TSharedPtr<CBlackboardAsset> NAssetRef::Load<CBlackboardAsset>( const FString&, CAssetSubsystem* );
template FString NAssetRef::GetPath<CBlackboardAsset>( const TSharedPtr<CBlackboardAsset>& );
template TSharedPtr<CStateMachineAsset> NAssetRef::Load<CStateMachineAsset>( const FString&, CAssetSubsystem* );
template FString NAssetRef::GetPath<CStateMachineAsset>( const TSharedPtr<CStateMachineAsset>& );
template TSharedPtr<CBehaviorTreeAsset> NAssetRef::Load<CBehaviorTreeAsset>( const FString&, CAssetSubsystem* );
template FString NAssetRef::GetPath<CBehaviorTreeAsset>( const TSharedPtr<CBehaviorTreeAsset>& );
