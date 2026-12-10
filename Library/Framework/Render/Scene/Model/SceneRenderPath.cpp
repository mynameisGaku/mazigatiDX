// SPDX-License-Identifier: MIT
#include "SceneRenderPath.h"
#include "Library/Core/Collection/String.h"

const char* NSceneRenderPath::GetName( ESceneRenderPath Path )
{
	switch ( Path )
	{
	case ESceneRenderPath::Forward: return "forward";
	case ESceneRenderPath::ForwardPlus: return "forward+";
	case ESceneRenderPath::Deferred: return "deferred";
	case ESceneRenderPath::DeferredPlus: return "deferred+";
	default: return "invalid";
	}
}

bool NSceneRenderPath::TryParse( const FString& Name, ESceneRenderPath& OutPath )
{
	constexpr ESceneRenderPath Paths[] = { ESceneRenderPath::Forward, ESceneRenderPath::ForwardPlus, ESceneRenderPath::Deferred, ESceneRenderPath::DeferredPlus }; // 選択可能な方式。
	for ( const ESceneRenderPath Path : Paths )
	{
		if ( Name.Equals( GetName( Path ), ESearchCase::IgnoreCase ) )
		{
			OutPath = Path;
			return true;
		}
	}
	return false;
}
