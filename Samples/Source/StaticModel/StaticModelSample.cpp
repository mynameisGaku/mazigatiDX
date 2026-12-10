// SPDX-License-Identifier: MIT
#include "StaticModelSample.h"

#include "Library/Core/Log/Log.h"
#include "Library/Framework/Render/Draw/ImmediateDraw.h"
#include "Library/Platform/System/CommandLine.h"
#include "Source/Catalog/SampleCatalog.h"
#include "Source/StaticModel/StaticModelGallery.h"
#include "Source/StaticModel/StaticModelSceneView.h"

namespace
{
	// ゲーム側は読み込み・描画・見た目の共通窓口だけを使う。
	const TSampleRegistrar<CStaticModelSample> Registrar( FSampleInfo { "StaticModel", "StaticModel: shared geometry", "Load an OBJ, create two instances and change opacity independently. On DX12, --model-scene-path=forward|forward+|deferred|deferred+ compares the same models and lights.", 17 } );
}

void CStaticModelSample::OnEnter()
{
	PathError.Reset();
	const FString Name( "--model-scene-path" ); // 値なし・空・重複を明示指定の誤りとして報告する。
	const FString Prefix = Name + "="; // 値つきの引数名。
	TOptional<FString> Request; // 未指定なら従来の見本を開く。
	for ( const FString& Argument : NCommandLine::Split( NCommandLine::Get() ) )
	{
		if ( Argument != Name && !Argument.StartsWith( Prefix ) )
		{
			continue;
		}
		if ( Request.IsSet() )
		{
			PathError = "Specify --model-scene-path only once.";
			break;
		}
		Request = Argument.Mid( Prefix.Len() );
	}
	if ( !Request.IsSet() )
	{
		SpawnObject<CStaticModelGallery>();
		return;
	}
	ESceneRenderPath Path {}; // 有効な名前を確認してから描画へ渡す。
	if ( PathError.IsEmpty() && NSceneRenderPath::TryParse( Request.GetValue(), Path ) )
	{
		SpawnObject<CStaticModelSceneView>( Path );
		return;
	}
	if ( PathError.IsEmpty() )
	{
		PathError = FString::Printf( "Unknown model scene path '%s'. Use --model-scene-path=forward, forward+, deferred or deferred+.", *Request.GetValue() );
	}
	LOG( LogTemp, Error, "StaticModel: %s", *PathError );
}

void CStaticModelSample::OnSampleDraw( FImmediateDraw& Screen )
{
	if ( !PathError.IsEmpty() )
	{
		Screen.Text( 16, 64, *PathError, FColor32::White );
	}
}
