// SPDX-License-Identifier: MIT
#include "WorldBuilder.h"

#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/World/Definition/WorldValidate.h"
#include "Library/Framework/World/Runtime/WorldScriptRegistry.h"

FWorldBuilder::FWorldBuilder( const FString& Name )
	: WorldName( Name )
{
}

FWorldObject& FWorldBuilder::Add( int32 Id, const FString& Name, int32 Parent )
{
	auto Entry = MakeUnique<FWorldObject>(); // 親子の宣言順に関係なく指定された番号を保つ。
	Entry->Id = Id;
	Entry->Name = Name;
	Entry->Parent = Parent;
	FWorldObject& Object = *Entry; // 所有権を渡した後も参照先は移動しない。
	Entries.Add( MoveTemp( Entry ) );
	return Object;
}

FWorldObject& FWorldBuilder::AddActor( const std::type_info& Type, int32 Id, const FString& Name, int32 Parent )
{
	FWorldObject& Object = Add( Id, Name, Parent ); // 型を指定しない配置と同じ規則で検証する。
	Object.ActorClass = CWorldScriptRegistry::FindActorName( Type );
	if ( Object.ActorClass.IsEmpty() && Type != typeid( CGameObject ) && Error.IsEmpty() )
	{
		Error = FString::Printf( "アクター #%d '%s' の型は登録されていません。", Id, *Name );
	}
	return Object;
}

bool FWorldBuilder::Build( FWorldDefinition& Out, FString& OutError ) const
{
	OutError = Error;
	if ( !OutError.IsEmpty() )
	{
		return false;
	}
	FWorldDefinition World; // 検査が終わるまで呼び出し元の定義は保持する。
	World.Name = WorldName;
	World.Settings = Settings;
	World.Objects.Reserve( Entries.Num() );
	for ( const auto& Entry : Entries )
	{
		if ( Entry->Id >= TNumericLimits<int32>::Max() - 1 )
		{
			OutError = "次の配置に使う番号を確保できません。";
			return false;
		}
		if ( World.NextId <= Entry->Id )
		{
			World.NextId = Entry->Id + 1;
		}
		World.Objects.Add( *Entry );
	}
	for ( const FWorldIssue& Issue : NWorld::ValidateWorld( World, nullptr ) )
	{
		if ( Issue.Severity == EWorldIssueSeverity::Error )
		{
			OutError = Issue.ToDisplayString();
			return false;
		}
	}
	Out = MoveTemp( World );
	return true;
}
