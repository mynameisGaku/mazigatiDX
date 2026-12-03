// SPDX-License-Identifier: MIT
#include "PostEffectsSources.h"

#include "Source/Common/SampleShaderSource.h"

bool NPostEffectsSources::CompileAll( CAssetSubsystem& Assets, FPostEffectsDemoState& State )
{
	// 広場の色と深度を描く入口は、場面の定数を共有する。
	const char* ScenePath = "Engine:/SampleShaders/PostEffects/Scene.hlsl";
	State.SceneVertex = NSampleShaderSource::Compile( Assets, EShaderStage::Vertex, ScenePath, "SceneVS" );
	State.ObjectPixel = NSampleShaderSource::Compile( Assets, EShaderStage::Pixel, ScenePath, "ObjectPS" );
	State.GroundPixel = NSampleShaderSource::Compile( Assets, EShaderStage::Pixel, ScenePath, "GroundPS" );
	// 明部の抽出、ぼかし、合成は、画面効果の定数を共有する。
	const char* ScreenPath = "Engine:/SampleShaders/PostEffects/Screen.hlsl";
	State.BrightPixel = NSampleShaderSource::Compile( Assets, EShaderStage::Pixel, ScreenPath, "BloomExtractPS" );
	State.BlurPixel = NSampleShaderSource::Compile( Assets, EShaderStage::Pixel, ScreenPath, "BloomBlurPS" );
	State.CompositePixel = NSampleShaderSource::Compile( Assets, EShaderStage::Pixel, ScreenPath, "CompositePS" );
	return State.SceneVertex.IsValid() && State.ObjectPixel.IsValid() && State.GroundPixel.IsValid() && State.BrightPixel.IsValid() && State.BlurPixel.IsValid() && State.CompositePixel.IsValid();
}
