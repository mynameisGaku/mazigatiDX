// SPDX-License-Identifier: MIT
#pragma once

// 対応する型だけを AssetRef.cpp で実体化し、各ローダーの見出しをゲームの全クラスに伝えない。
template<typename T>
TSharedPtr<T> NAssetRef::Load( const FString& Path, CAssetSubsystem* Assets )
{
	if ( Path.IsEmpty() || !NAssetService::IsMainThread() )
	{
		return {};
	}
	if ( !Assets )
	{
		Assets = GetAppSubsystem<CAssetSubsystem>();
	}
	if ( !Assets )
	{
		return {};
	}
	if constexpr ( bIsSame<T, CModel> )
	{
		return Assets->LoadModel( Path );
	}
	else if constexpr ( bIsSame<T, CTexture> )
	{
		return Assets->LoadTexture( Path );
	}
	else if constexpr ( bIsSame<T, CSound> )
	{
		return Assets->LoadSound( Path );
	}
	else if constexpr ( bIsSame<T, CSpriteSheet> )
	{
		return Assets->LoadSpriteSheet( Path );
	}
	else if constexpr ( bIsSame<T, CModelAnimationAsset> )
	{
		return Assets->LoadModelAnimations( Path );
	}
	else if constexpr ( bIsSame<T, CWorldAsset> )
	{
		return Assets->LoadWorld( Path );
	}
	else if constexpr ( bIsSame<T, CEffectAsset> )
	{
		return Assets->LoadEffect( Path );
	}
	else if constexpr ( bIsSame<T, CBlackboardAsset> )
	{
		return Assets->LoadBlackboard( Path );
	}
	else if constexpr ( bIsSame<T, CStateMachineAsset> )
	{
		return Assets->LoadStateMachine( Path );
	}
	else if constexpr ( bIsSame<T, CBehaviorTreeAsset> )
	{
		return Assets->LoadBehaviorTree( Path );
	}
}

// 読み込み時の絶対パスをそのまま別のプロジェクトに持ち出さない。
template<typename T>
FString NAssetRef::GetPath( const TSharedPtr<T>& Object )
{
	return Object ? MakeReferencePath( Object->GetPath() ) : FString();
}
