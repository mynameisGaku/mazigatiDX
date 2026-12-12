// SPDX-License-Identifier: MIT
#include "ModelScenePassSubsystem.h"

#include "Library/Framework/Engine/Engine.h"

REGISTER_SUBSYSTEM( CModelScenePassSubsystem )

bool CModelScenePassSubsystem::HasBindings() const
{
	return PostLights.IsBound() || PostDepthPrepass.IsBound() || PostGBuffer.IsBound() || PostOpaqueRender.IsBound() || PreTranslucency.IsBound() || PreComposite.IsBound() || PostView.IsBound();
}

void CModelScenePassSubsystem::Deinitialize()
{
	PostLights.Clear();
	PostDepthPrepass.Clear();
	PostGBuffer.Clear();
	PostOpaqueRender.Clear();
	PreTranslucency.Clear();
	PreComposite.Clear();
	PostView.Clear();
	CAppSubsystem::Deinitialize();
}
