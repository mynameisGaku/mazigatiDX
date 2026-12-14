// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Reflection/GXMacros.h"
#include "Library/Framework/Reflection/GXType.h"

namespace NGXReflection
{
	// 完全修飾名で調べる。登録のない型では nullptr を返す。
	const FGXType* FindType( const FString& Name );

	// 実際の C++ 型で調べる。別の型を同名の登録で代用しない。
	const FGXType* FindType( const std::type_info& Native );

	// 型を指定して公開情報を取得する。未登録なら nullptr を返す。
	template<typename T>
	const FGXType* FindType()
	{
		return FindType( typeid( T ) );
	}

#if !defined( MAZIGATI_LIVE_CLASS_DLL )
	// 生成した情報をゲーム本体に登録する。宣言元が異なる項目や重複した型は拒否する。
	template<typename T, typename TParent>
	bool Register( FGXType&& Type )
	{
		if constexpr ( !bIsVoid<TParent> )
		{
			static_assert( !bIsSame<T, TParent> && bIsConvertible<T*, TParent*>, "GX requires an accessible base class" );
			Type.ParentType = &typeid( TParent );
			Type.Upcast = []( const void* Object ) -> const void*
			{
				return static_cast<const TParent*>( static_cast<const T*>( Object ) );
			};
		}
		return Type.Publish( typeid( T ), bIsEnum<T> );
	}
#endif

	// 指定したメンバーを読み取る。構造体はドットでたどる。失敗時に出力を変えない。
	template<typename T>
	bool GetProperty( const T& Instance, const FString& Path, FWorldProp& Out )
	{
		const FGXType* Type = FindType<T>(); // 呼び出し元の参照の型からたどる。
		return Type && Type->GetProperty( Instance, Path, Out );
	}

	// 値の名前を使って設定する。型が合わない場合や変更を許さない項目では失敗する。
	template<typename T>
	bool SetProperty( T& Instance, const FWorldProp& Value )
	{
		const FGXType* Type = FindType<T>(); // 指定した実体にない項目は書き換えない。
		return Type && Type->SetProperty( Instance, Value );
	}
}
