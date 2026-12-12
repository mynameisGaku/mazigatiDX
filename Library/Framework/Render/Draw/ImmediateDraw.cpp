#include "ImmediateDraw.h"
#include "Library/Core/Interfaces/Render/IDrawExecutor.h"

void FImmediateDraw::Flush()
{
	if ( Storage.Words.Num() == 0 )
	{
		return;
	}

	if ( Executor != nullptr )
	{
		Executor->Execute( GetCommands() );
	}
	Storage.Clear();
}
