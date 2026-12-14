// SPDX-License-Identifier: MIT
#include "WorldScriptRegistry.h"

#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/World/Runtime/WorldSpawner.h"

namespace
{
	constexpr const char* RestoreExistingScriptValues = "RestoreExistingScriptValues"; // 実行時の保存から再配置した場合だけ、先に作成した部品を更新する。

	// 生成用に登録した名前の下へ値をまとめる。型情報がないクラスは登録名だけを記録する。
	bool CaptureClassValues( const CObject& Instance, const FString& Name, FWorldObject& Definition )
	{
		const FGXType* Type = NGXReflection::FindType( typeid( Instance ) ); // 名前が別の型と一致しても実体の型を優先する。
		if ( !Type )
		{
			return true;
		}
		TArray<FWorldProp> Values; // 別のバージョンが書き込んだ未知の項目は配置側に残す。
		if ( !Type->GetEditableProperties( Instance, Values ) )
		{
			return false;
		}
		for ( const FWorldProp& Value : Values )
		{
			Definition.SetClassProp( Name, Value );
		}
		return true;
	}
}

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

FString CWorldScriptRegistry::FindRegisteredName( const std::type_info& Type, bool bActor )
{
	FString Found; // 登録表の走査順に依存しないよう、複数の候補があるときは先頭の名前を選ぶ。
	for ( const auto& [Name, Entry] : Entries() )
	{
		if ( ( bActor ? Entry.Spawn != nullptr : Entry.Attach != nullptr ) && *Entry.Type == Type && ( Found.IsEmpty() || Name < Found ) )
		{
			Found = Name;
		}
	}
	return Found;
}

FString CWorldScriptRegistry::FindActorName( const std::type_info& Type )
{
	GAME_THREAD_ONLY( FString() );
	return FindRegisteredName( Type, true );
}

bool CWorldScriptRegistry::CaptureProperties( const CGameObject& Object, FWorldObject& Out )
{
	GAME_THREAD_ONLY( false );
	FWorldObject Staged; // 配置の本体と部品がそろってから書き戻す。メッシュなどの形状は複製しない。
	Staged.ClassProperties = Out.ClassProperties;
	Staged.ActorClass = FindRegisteredName( typeid( Object ), true );
	if ( Staged.ActorClass.IsEmpty() )
	{
		Staged.ActorClass = Out.ActorClass; // 読み込めず標準の物体を置いた場合にも元の型名を残す。
	}
	else if ( !CaptureClassValues( Object, Staged.ActorClass, Staged ) )
	{
		return false;
	}
	for ( int32 Index = 0; Index < Object.GetNumComponents(); ++Index )
	{
		const CComponent* Part = Object.GetComponentAt( Index ); // 破棄予定の部品は再生時に復活させない。
		if ( Part->IsPendingDestroy() )
		{
			continue;
		}
		const FString Name = FindRegisteredName( typeid( *Part ), false ); // 組み込み部品はスクリプト扱いにしない。
		if ( Name.IsEmpty() )
		{
			continue;
		}
		if ( Staged.Scripts.Contains( Name ) || !CaptureClassValues( *Part, Name, Staged ) )
		{
			return false;
		}
		Staged.Scripts.Add( Name );
	}
	for ( int32 Index = 0; Index < Out.Scripts.Num(); ++Index )
	{
		const FString& Name = Out.Scripts[Index]; // 実行環境にない部品の登録名と設定は編集用に保つ。
		const FEntry* Entry = Entries().Find( Name ); // 現在の本体で生成可能な部品は実体の有無を優先する。
		if ( !Entry || !Entry->Attach )
		{
			Staged.Scripts.Insert( Name, NMath::Min( Index, Staged.Scripts.Num() ) );
		}
		else if ( !Staged.Scripts.Contains( Name ) )
		{
			Staged.ClearClassProps( Name );
		}
	}
	if ( !Staged.ActorClass.IsEmpty() && !Staged.Scripts.IsEmpty() )
	{
		if ( !Out.Extra.is_null() && !Out.Extra.is_object() )
		{
			return false;
		}
		// 再配置時に OnSpawn が先に部品を作ることがある。通常の配置ではコード側の初期化を優先する。
		Out.Extra[RestoreExistingScriptValues] = true;
	}
	else if ( Out.Extra.is_object() )
	{
		Out.Extra.erase( RestoreExistingScriptValues );
	}
	Out.ActorClass = MoveTemp( Staged.ActorClass );
	Out.Scripts = MoveTemp( Staged.Scripts );
	Out.ClassProperties = MoveTemp( Staged.ClassProperties );
	return true;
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
		CComponent* Existing = nullptr; // OnSpawn や先に付けた部品が追加した同一型だけを再利用する。
		for ( int32 Index = 0; Index < Owner.GetNumComponents(); ++Index )
		{
			CComponent* Part = Owner.GetComponentAt( Index ); // 取り外しを予約した部品は対象外。
			if ( !Part->IsPendingDestroy() && typeid( *Part ) == *Entry->Type )
			{
				Existing = Part;
				break;
			}
		}
		const auto& Extra = Context.Definition.Extra; // 実行中に保存した配置だけが、既存部品への反映を指定する。
		if ( Existing && !( Extra.contains( RestoreExistingScriptValues ) && Extra[RestoreExistingScriptValues] == true ) )
		{
			Context.Warn( "C++ スクリプト '" + Name + "' は既に付いているため、重複する追加を見送りました。" );
			continue;
		}
		const FAttach Attach = Entry->Attach; // OnAttach が戻った後は登録表のアドレスを参照しない。
		Attach( Owner, Name, Context.Definition, Existing );
	}
}
