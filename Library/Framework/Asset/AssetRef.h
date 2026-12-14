// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/String.h"
#include "Library/Core/Memory/SharedPtr.h"

class CAssetSubsystem;
class CModel;
class CTexture;
class CSound;
class CSpriteSheet;
class CModelAnimationAsset;
class CWorldAsset;
class CEffectAsset;
class CBlackboardAsset;
class CStateMachineAsset;
class CBehaviorTreeAsset;

namespace NAssetRef
{
	// ゲームの素材を型に対応したローダーで読む。空の指定、別スレッド、読み込み失敗時は空の参照を返す。
	template<typename T>
	TSharedPtr<T> Load( const FString& Path, CAssetSubsystem* Assets = nullptr );

	// 読み込んだ素材を保存用の名前に戻す。空の参照なら空文字列を返す。
	template<typename T>
	FString GetPath( const TSharedPtr<T>& Object );

	// 解決済みのパスをプロジェクト相対または Engine:/ 形式に戻す。範囲外は元のパスを保つ。
	FString MakeReferencePath( const FString& File );
}

// 素材の型と参照先だけを保持する。読み込んだ実体の寿命は呼び出し元が決める。
template<typename T>
class TAssetRef
{
public:
	// 参照先を持たない状態で作る。
	TAssetRef() = default;

	// アセットの相対名を保存する。ファイルや描画装置にはまだアクセスしない。
	explicit TAssetRef( const FString& InPath ) : Path( InPath ) {}

	// エディターで指定した名前を取得する。
	const FString& GetPath() const { return Path; }

	// 参照先が未設定なら true。ファイルの有無は読み込み時に判定する。
	bool IsEmpty() const { return Path.IsEmpty(); }

	// 指定したアセット管理から実体を得る。読み込みに失敗すると空の参照を返す。
	TSharedPtr<T> Load( CAssetSubsystem& Assets ) const { return NAssetRef::Load<T>( Path, &Assets ); }

private:
	FString Path; // ゲームの素材フォルダーからの相対名または共有素材の名前。
};
