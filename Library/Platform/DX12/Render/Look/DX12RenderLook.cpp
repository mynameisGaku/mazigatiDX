// SPDX-License-Identifier: MIT
#include "DX12RenderLook.h"

#include "Library/Platform/StartupBackend.h"
#include "Library/Platform/System/CommandLine.h"

ERenderLook NDX12RenderLook::GetRequested( bool* bOutValid )
{
	ERenderLook Look = CStartupBackend::GetProjectLook(); // 起動引数がなければプロジェクトで選んだ見た目を使う。
	bool bValid = true;
	if ( const TOptional<FString> Option = NCommandLine::GetValue( "dx12-look" ); Option.IsSet() && !NRenderLook::TryParse( Option.GetValue().GetData(), Look ) )
	{
		Look = ERenderLook::Compat;
		bValid = false;
	}
	if ( bOutValid )
	{
		*bOutValid = bValid;
	}
	return Look;
}
