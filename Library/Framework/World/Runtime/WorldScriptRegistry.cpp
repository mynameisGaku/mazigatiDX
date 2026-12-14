// SPDX-License-Identifier: MIT
#include "WorldScriptRegistry.h"

#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/World/Runtime/WorldSpawner.h"

TMap<FString, CWorldScriptRegistry::FEntry>& CWorldScriptRegistry::Entries()
{
	static TMap<FString, FEntry> Table; // 静的な型登録が始まるまで構築しない。
	return Table;
}

bool CWorldScriptRegistry::Add( const FString& Name, const std::type_info& Type, FSpawn Spawn, FAttach Attach )
{
	GAME_THREAD_ONLY( false );
	if ( Name == "CGameObject" || !NWorld::IsValidClassName( Name ) )
	{
		return false;
	}
	auto& Table = Entries(); // 生成関数を実行中に別の型が登録されても、表の中への参照を持ち越さない。
	if ( FEntry* Existing = Table.Find( Name ) )
	{
		if ( Existing->Type != &Type )
		{
			*Existing = {}; // リンク順で実行するクラスが変わらないようにする。
		}
		return false;
	}
	Table.Add( Name, FEntry{ &Type, Spawn, Attach } );
	return true;
}

TSharedPtr<CGameObject> CWorldScriptRegistry::SpawnActor( CScene& Scene, const FString& Name, const FWorldObject* Definition )
{
	GAME_THREAD_ONLY( TSharedPtr<CGameObject>() );
	if ( Name.IsEmpty() || Name == "CGameObject" )
	{
		return Scene.SpawnObject<CGameObject>();
	}
	const FEntry* Entry = Entries().Find( Name ); // 読み込んだ名前から外部コードを探さず、登録済みの型だけを使う。
	const FSpawn Spawn = Entry ? Entry->Spawn : nullptr; // OnSpawn で登録表が移動しても生成処理を続けられる。
	return Spawn ? Spawn( Scene, Name, Definition ) : TSharedPtr<CGameObject>();
}

void CWorldScriptRegistry::AttachScripts( FWorldSpawnContext& Context )
{
	GAME_THREAD_ONLY();
	CGameObject& Owner = Context.Object; // 組み込み部品と同じ配置物に付ける。
	for ( const FString& Name : Context.Definition.Scripts )
	{
		if ( !Owner.IsAlive() )
		{
			break;
		}
		const FEntry* Entry = Entries().Find( Name ); // 見つからない名前はワールドに残す。
		if ( !Entry || !Entry->Attach )
		{
			Context.Warn( "C++ スクリプト '" + Name + "' を特定できないため、追加を見送りました。" );
			continue;
		}
		bool bAttached = false; // OnSpawn や先に付けた部品が追加した同一型だけを除く。派生型は別の処理として扱う。
		for ( int32 Index = 0; Index < Owner.GetNumComponents(); ++Index )
		{
			const CComponent* Part = Owner.GetComponentAt( Index ); // 取り外しを予約した部品は対象外。
			if ( !Part->IsPendingDestroy() && typeid( *Part ) == *Entry->Type )
			{
				bAttached = true;
				break;
			}
		}
		if ( bAttached )
		{
			Context.Warn( "C++ スクリプト '" + Name + "' は既に付いているため、重複する追加を見送りました。" );
			continue;
		}
		const FAttach Attach = Entry->Attach; // OnAttach が戻った後は登録表のアドレスを参照しない。
		Attach( Owner, Name, Context.Definition );
	}
}
