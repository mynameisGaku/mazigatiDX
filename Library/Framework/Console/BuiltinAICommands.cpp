// SPDX-License-Identifier: MIT
#include "BuiltinCommandHelpers.h"

#include "Library/Framework/AI/BehaviorTreeComponent.h"
#include "Library/Framework/AI/Registry/AIPartsCatalog.h"
#include "Library/Framework/AI/StateMachineComponent.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Object/GameObject.h"
#include "Library/Framework/Scene/Scene.h"

// 組み込みのコマンド: AI（ステートマシン・ビヘイビアツリー）
void NConsole::NBuiltin::RegisterAICommands( FConsoleRegistry& Registry )
{
	const auto Add = [&Registry]( const char* Name, const char* Description, auto&& Function, const TArray<FConsoleArgSpec>& Args, const char* Category )
	{
		AddCommand( Registry, Name, Description, Forward<decltype( Function )>( Function ), Args, Category );
	};

	Add( "ai.dump", "Show the state machines and behavior trees in the current scene (state, active nodes, blackboard, recent transitions)",
		 []( FConsoleContext& Context, TOptional<int64> ObjectId )
		 {
			 CScene* Scene = FindCurrentScene();
			 if ( Scene == nullptr )
			 {
				 Context.Error( "no scene" );
				 return false;
			 }
			 int32 Count = 0;
			 for ( const TSharedPtr<CGameObject>& Object : Scene->GetObjects() )
			 {
				 CStateMachineComponent* Machine = Object.IsValid() ? Object->GetComponent<CStateMachineComponent>() : nullptr;
				 CBehaviorTreeComponent* Brain = Object.IsValid() ? Object->GetComponent<CBehaviorTreeComponent>() : nullptr;
				 if ( ( Machine == nullptr && Brain == nullptr ) || ( ObjectId.IsSet() && static_cast<int64>( Object->GetId() ) != ObjectId.GetValue() ) )
				 {
					 continue;
				 }
				 if ( Machine != nullptr )
				 {
					 Context.Print( FString::Printf( "#%llu %s: %s", static_cast<unsigned long long>( Object->GetId() ), *Object->GetDebugName(), *Machine->Describe() ) );
					 ++Count;
				 }
				 if ( Brain != nullptr )
				 {
					 Context.Print( FString::Printf( "#%llu %s: %s", static_cast<unsigned long long>( Object->GetId() ), *Object->GetDebugName(), *Brain->Describe() ) );
					 ++Count;
				 }
			 }
			 Context.Print( FString::Printf( "%d AI component(s)", Count ) );
			 return true;
		 },
		 { { "object", "Object id. Without it, shows every object that has a state machine or a behavior tree." } }, CategoryAI );

	Add( "ai.parts", "Write the catalog of the registered AI parts (names, categories, parameter schemas) for the editor executable (Editor.exe)",
		 []( FConsoleContext& Context, TOptional<FString> Path )
		 {
			 CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
			 if ( Assets == nullptr )
			 {
				 Context.Error( "no asset subsystem" );
				 return false;
			 }
			 const FString Relative = Path.IsSet() ? Path.GetValue() : FString( NAI::DefaultPartsCatalogPath );
			 if ( !NAI::SavePartsCatalog( *Assets, Relative ) )
			 {
				 Context.Error( "could not write '" + Relative + "'" );
				 return false;
			 }
			 Context.Print( "wrote the parts catalog: " + Relative + " (under the asset folder)" );
			 return true;
		 },
		 { { "path", "Path under the asset folder. Default: AI/AIParts.gxparts." } }, CategoryAI );

	Add( "ai.event", "Send an event to the state machine of an object",
		 []( FConsoleContext& Context, int64 ObjectId, const FString& Event )
		 {
			 const TSharedPtr<CGameObject> Object = FindObjectByIdSafe( ObjectId );
			 CStateMachineComponent* Machine = Object.IsValid() ? Object->GetComponent<CStateMachineComponent>() : nullptr;
			 if ( Machine == nullptr )
			 {
				 Context.Error( "the object has no state machine" );
				 return false;
			 }
			 Machine->SendEvent( Event );
			 Context.Print( "sent '" + Event + "'" );
			 return true;
		 },
		 { { "object", "Object id." }, { "event", "Event name (a transition's On / Event condition)." } }, CategoryAI );
}
