// SPDX-License-Identifier: MIT
#include "RenderPassSubsystem.h"
#include "Library/Framework/Engine/Engine.h"

REGISTER_SUBSYSTEM( CRenderPassSubsystem )

void CRenderPassSubsystem::Deinitialize()
{
	PreRender.Clear();
	PostRender.Clear();
	CAppSubsystem::Deinitialize();
}
