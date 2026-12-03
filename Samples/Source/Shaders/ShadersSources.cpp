// SPDX-License-Identifier: MIT
#include "ShadersSources.h"

#include "Source/Common/SampleShaderSource.h"

bool NShadersSources::CompileAll( CAssetSubsystem& Assets, FShadersDemoState& State )
{
	// 物体と地面は、同じ頂点の入出力と定数を使う。
	const char* ScenePath = "Engine:/SampleShaders/Shaders/Scene.hlsl";
	State.ObjectVertex = NSampleShaderSource::Compile( Assets, EShaderStage::Vertex, ScenePath, "SceneVS" );
	State.ObjectPixels[0] = NSampleShaderSource::Compile( Assets, EShaderStage::Pixel, ScenePath, "ToonPS" );
	State.ObjectPixels[1] = NSampleShaderSource::Compile( Assets, EShaderStage::Pixel, ScenePath, "NormalPS" );
	State.ObjectPixels[2] = NSampleShaderSource::Compile( Assets, EShaderStage::Pixel, ScenePath, "DepthPS" );
	// うねりは頂点側で付け、色はトゥーンと共通にする。
	State.ObjectPixels[3] = State.ObjectPixels[0];
	State.GroundPixels[0] = NSampleShaderSource::Compile( Assets, EShaderStage::Pixel, ScenePath, "RipplePS" );
	State.GroundPixels[1] = NSampleShaderSource::Compile( Assets, EShaderStage::Pixel, ScenePath, "CheckerPS" );

	// UI に表示する順番で、画面効果の入口を並べる。
	const char* ScreenPath = "Engine:/SampleShaders/Shaders/Screen.hlsl";
	const char* Entries[FShadersDemoState::NumPostModes] = { "CopyPS", "GrayscalePS", "VignettePS", "PixelatePS", "DistortPS" };
	// 使う入口がすべて作れたときだけ、サンプルを開始する。
	bool bReady = State.ObjectVertex.IsValid();
	for ( const TSharedPtr<CShader>& Shader : State.ObjectPixels )
	{
		bReady = bReady && Shader.IsValid();
	}
	for ( const TSharedPtr<CShader>& Shader : State.GroundPixels )
	{
		bReady = bReady && Shader.IsValid();
	}
	for ( int32 Mode = 0; Mode < FShadersDemoState::NumPostModes; ++Mode )
	{
		State.PostPixels[Mode] = NSampleShaderSource::Compile( Assets, EShaderStage::Pixel, ScreenPath, Entries[Mode] );
		bReady = bReady && State.PostPixels[Mode].IsValid();
	}
	return bReady;
}
