// SPDX-License-Identifier: MIT
#include "GXReflection.h"
#include "Library/Core/Memory/UniquePtr.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Core/Thread/Mutex.h"

namespace
{
	// 登録はゲーム本体だけが行う。型情報本体のアドレスは追加時にも変わらない。
	struct FTypeTable
	{
		FMutex Mutex; // 登録が進んでいる間の検索も保護する。
		TMap<FString, TUniquePtr<FGXType>> ByName; // 型情報をプログラムの終了まで保持する。
		TMap<const std::type_info*, const FGXType*> ByType; // C++ の型で参照するための索引。
	};

	// ソースをまたぐ静的な登録順に左右されないよう、初回に作成する。
	FTypeTable& Types()
	{
		static FTypeTable Table; // ゲーム本体で一つだけ持つ。
		return Table;
	}
}

bool FGXType::Publish( const std::type_info& Native, bool bEnum )
{
	GAME_THREAD_ONLY( false );
	if ( !bValid || !NWorld::IsValidClassName( Name ) || bEnum != ( Kind == EGXTypeKind::Enum ) || ( bEnum ? !Properties.IsEmpty() : !EnumValues.IsEmpty() ) )
	{
		return false;
	}
	for ( const auto& Field : Properties )
	{
		if ( !Field.OwnerType || *Field.OwnerType != Native || !Field.Address || Field.Name.IsEmpty() || Field.Name.Contains( "." ) || ( !Field.bStruct && ( !Field.Read || !Field.Write ) ) )
		{
			return false;
		}
	}
	auto& Table = Types(); // 登録済みの型と名前を同時に照合する。
	FScopedLock Lock( Table.Mutex ); // 両方の索引がそろってから検索に公開する。
	if ( Table.ByName.Contains( Name ) || Table.ByType.Contains( &Native ) )
	{
		return false;
	}
	NativeType = &Native;
	auto Owned = MakeUnique<FGXType>( MoveTemp( *this ) ); // 後から型が増えても先に取得した参照を保つ。
	const FGXType* Stored = Owned.Get(); // 所有権を渡した後も同じ場所を参照できる。
	Table.ByName.Add( Stored->Name, MoveTemp( Owned ) );
	Table.ByType.Add( &Native, Stored );
	return true;
}

const FGXType* NGXReflection::FindType( const FString& Name )
{
	auto& Table = Types(); // 名前の大文字小文字を含めて照合する。
	FScopedLock Lock( Table.Mutex ); // 取得した情報は変更も削除もされない。
	const auto* Found = Table.ByName.Find( Name ); // 登録のない名前なら空。
	return Found ? Found->Get() : nullptr;
}

const FGXType* NGXReflection::FindType( const std::type_info& Native )
{
	auto& Table = Types(); // ゲーム本体では型情報のアドレスで直接引く。
	FScopedLock Lock( Table.Mutex ); // 登録と検索で同じ索引を使う。
	if ( const auto* Found = Table.ByType.Find( &Native ) )
	{
		return *Found;
	}
	// 差し替えた DLL の型情報は本体とアドレスが異なる。解放される側のアドレスを保存しない。
	for ( const auto& [Type, Entry] : Table.ByType )
	{
		if ( *Type == Native )
		{
			return Entry;
		}
	}
	return nullptr;
}
