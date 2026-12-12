// SPDX-License-Identifier: MIT
#include "RenderPassSubsystem.h"
#include "Library/Framework/Engine/Engine.h"

REGISTER_SUBSYSTEM( CRenderPassSubsystem )

bool CRenderPassSubsystem::HasViewBindings() const
{
	return DepthPrepass.IsBound() || BasePass.IsBound() || Shadows.IsBound() || Lighting.IsBound() || Sky.IsBound() || Translucency.IsBound() || PostProcess.IsBound();
}

void CRenderPassSubsystem::Deinitialize()
{
	PreRender.Clear();
	DepthPrepass.Clear();
	BasePass.Clear();
	Shadows.Clear();
	Lighting.Clear();
	Sky.Clear();
	Translucency.Clear();
	PostProcess.Clear();
	PostRender.Clear();
	CAppSubsystem::Deinitialize();
}
