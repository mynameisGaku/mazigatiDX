// SPDX-License-Identifier: MIT
#include "ComputeTexture.h"

#include "Library/Core/Interfaces/Render/ITextureDrawSource.h"
#include "Library/Framework/Engine/Engine.h"

CComputeTexture::CComputeTexture( const FString& InName, int32 InHandle, int32 InWidth, int32 InHeight )
	: CTexture( InName, InHandle, false )
	, Width( InWidth )
	, Height( InHeight )
{
	SetKnownSize( InWidth, InHeight );
}

bool CComputeTexture::GetTextureResource( FTextureResourceHandle& Out ) const
{
	ITextureDrawSource* Source = GetAppSubsystem<ITextureDrawSource>(); // 番号から GPU 資源を引く所有先。
	return Source && GetHandle() >= 0 && Source->GetTextureResource( GetHandle(), Out );
}
