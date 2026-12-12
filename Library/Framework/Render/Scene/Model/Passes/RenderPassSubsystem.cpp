// SPDX-License-Identifier: MIT
#include "RenderPassSubsystem.h"

#include "Library/Framework/Engine/Engine.h"

REGISTER_SUBSYSTEM( CRenderPassSubsystem )

bool CRenderPassSubsystem::HasBindings() const
{
	return PostLights.IsBound() || PostDepthPrepass.IsBound() || PostGBuffer.IsBound() || PostOpaqueRender.IsBound() || PreTranslucency.IsBound() || PreComposite.IsBound() || PostRender.IsBound();
}

void CRenderPassSubsystem::Deinitialize()
{
	PostLights.Clear();
	PostDepthPrepass.Clear();
	PostGBuffer.Clear();
	PostOpaqueRender.Clear();
	PreTranslucency.Clear();
	PreComposite.Clear();
	PostRender.Clear();
	CAppSubsystem::Deinitialize();
}
