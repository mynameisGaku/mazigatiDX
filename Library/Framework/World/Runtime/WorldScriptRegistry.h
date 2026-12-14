// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Map.h"
#include "Library/Framework/LiveCoding/LiveGameClass.h"
#include "Library/Framework/Reflection/GXReflection.h"
#include "Library/Framework/World/Runtime/WorldProperty.h"

struct FWorldSpawnContext;

// ゲームが起動時に登録した型だけを、配置物の本体またはその部品として生成する。
class CWorldScriptRegistry
{
public:
#if !defined( MAZIGATI_LIVE_CLASS_DLL )
	// 引数なしで生成できるアクターを登録する。名前が不正か登録済みなら失敗する。
	template<typename T, typename TParent>
	static bool RegisterActor( const FString& Name )
	{
		static_assert( !bIsSame<T, TParent> && bIsBaseOf<CGameObject, TParent> && bIsConvertible<T*, TParent*> && bIsDefaultConstructible<T>, "A world actor needs a public game object base and a default constructor" );
		return Add( Name, typeid( T ), &SpawnInitialized<T>, nullptr );
	}

	// 配置物に付けて更新する部品を登録する。名前が不正か登録済みなら失敗する。
	template<typename T, typename TParent>
	static bool RegisterScript( const FString& Name )
	{
		static_assert( !bIsSame<T, TParent> && bIsBaseOf<CComponent, TParent> && bIsConvertible<T*, TParent*> && bIsConvertible<T*, ITickable*> && bIsDefaultConstructible<T>, "A world script needs public component and tickable bases and a default constructor" );
		return Add( Name, typeid( T ), nullptr, &AttachInitialized<T> );
	}
#endif

	// ゲームスレッドで指定の型に配置の値を渡して生成する。名前が空なら既定の物体、解決できなければ空の参照を返す。
	static TSharedPtr<CGameObject> SpawnActor( CScene& Scene, const FString& Name, const FWorldObject* Definition = nullptr );

	// ゲームスレッドでアクターの型から登録名を調べる。未登録または標準の CGameObject なら空。
	static FString FindActorName( const std::type_info& Type );

	// 登録した本体と部品の現在値を配置へ写す。重複する部品や復元できない値があれば出力を変えずに失敗する。
	static bool CaptureProperties( const CGameObject& Object, FWorldObject& Out );

	// 位置と標準部品がそろった配置物に定義順で付ける。未登録や重複は報告し、所有者が破棄されたら終了する。
	static void AttachScripts( FWorldSpawnContext& Context );

private:
	using FSpawn = TSharedPtr<CGameObject> ( * )( CScene&, const FString&, const FWorldObject* ); // ゲーム本体に残すアクターの生成関数。
	using FAttach = CComponent* ( * )( CGameObject&, const FString&, const FWorldObject&, CComponent* ); // ゲーム本体に残す部品の生成と設定。

#if !defined( MAZIGATI_LIVE_CLASS_DLL )
	// 型の代入処理を通して生成時に一度だけ値を設定する。未知の型や項目は無視する。
	template<typename T>
	static void ApplyProperties( T& Instance, const FWorldObject& Definition, const FString& Name )
	{
		const auto* Values = Definition.ClassProperties.Find( Name ); // 別のクラスの同名の項目とは共有しない。
		if ( Values )
		{
			if ( const auto* Type = NGXReflection::FindType<T>() )
			{
				for ( const auto& Value : *Values )
				{
					Type->SetProperty( Instance, Value );
				}
			}
		}
	}

	// 配置データがある場合だけ、OnSpawn に先立って宣言済みの項目を設定する。
	template<typename T>
	static TSharedPtr<CGameObject> SpawnInitialized( CScene& Scene, const FString& Name, const FWorldObject* Definition )
	{
		const auto Initialize = [&]( T& Instance ) // 配置を指定しない直接生成では宣言時の値を保つ。
		{
			if ( Definition )
			{
				ApplyProperties( Instance, *Definition, Name );
			}
		};
		return Scene.SpawnObjectInitialized<T>( Initialize );
	}

	// 本体が先に用意した部品を再利用する。新規追加の場合は OnAttach に先立って設定する。
	template<typename T>
	static CComponent* AttachInitialized( CGameObject& Owner, const FString& Name, const FWorldObject& Definition, CComponent* Existing )
	{
		if ( T* Instance = Cast<T>( Existing ) )
		{
			ApplyProperties( *Instance, Definition, Name );
			return Instance;
		}
		return Owner.AddComponentInitialized<T>( [&]( T& Instance ) { ApplyProperties( Instance, Definition, Name ); } );
	}
#endif

	// 種類が一致する生成関数だけを呼び出す。名前の衝突時には両方を空にする。
	struct FEntry
	{
		const std::type_info* Type = nullptr; // 既存の部品と型が完全に一致するか調べる。
		FSpawn Spawn = nullptr; // アクターの生成。
		FAttach Attach = nullptr; // 部品の追加。
	};

	// 起動時に作るゲーム本体の登録表。ワールドが消えても型は使い回す。
	static TMap<FString, FEntry>& Entries();

	// 同じ型に別名がある場合は名前順で一つに決める。生成できない種類や無効な登録を除く。
	static FString FindRegisteredName( const std::type_info& Type, bool bActor );

	// マクロから受け取った型名と生成関数を対応付ける。異なる型が同じ名前を使ったら双方を無効にする。
	static bool Add( const FString& Name, const std::type_info& Type, FSpawn Spawn, FAttach Attach );
};

// 更新と描画は本体・差し替え先の両方に登録し、生成と破棄は常にゲーム本体に残す。
#if defined( MAZIGATI_LIVE_CLASS_DLL )
#define REGISTER_WORLD_ACTOR( Type, Parent ) REGISTER_LIVE_GAME_CLASS( Type )
#define REGISTER_WORLD_SCRIPT( Type, Parent ) REGISTER_LIVE_GAME_CLASS( Type )
#else
#define REGISTER_WORLD_ACTOR( Type, Parent ) REGISTER_LIVE_GAME_CLASS( Type ) static const bool MAZIGATI_LIVE_JOIN( GRegisteredWorldActor, __LINE__ ) = CWorldScriptRegistry::RegisterActor<Type, Parent>( #Type );
#define REGISTER_WORLD_SCRIPT( Type, Parent ) REGISTER_LIVE_GAME_CLASS( Type ) static const bool MAZIGATI_LIVE_JOIN( GRegisteredWorldScript, __LINE__ ) = CWorldScriptRegistry::RegisterScript<Type, Parent>( #Type );
#endif
