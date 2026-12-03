// SPDX-License-Identifier: MIT
#include "Source/Common/FxaaPass.h"

#include "Library/Core/Log/Log.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Gpu/Shader.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Render/Draw/DrawContext.h"

DEFINE_LOG_CATEGORY_STATIC( LogFxaaPass, Log )

TSharedPtr<CShader> NFxaaPass::LoadShader( CAssetSubsystem& Assets )
{
	// サンプルで共有する輪郭補正のシェーダー。
	const TOptional<FString> Path = Assets.ResolvePath( "Engine:/Shaders/DX12/Fxaa.hlsl" );
	if ( !Path.IsSet() )
	{
		return {};
	}
	// コンパイルに失敗したときは、描画を続けられるよう空を返す。
	FString Error;
	TSharedPtr<CShader> Shader = CShader::CompileFile( EShaderStage::Pixel, Path.GetValue(), "FxaaPS", &Error, "5_0" );
	if ( !Shader )
	{
		LOG( LogFxaaPass, Warning, "FxaaPS: %s", *Error );
	}
	return Shader;
}

bool NFxaaPass::Record( FDrawContext& Draw, const TSharedPtr<CShader>& Shader, const TSharedPtr<CRenderTarget>& Source, float32 X, float32 Y )
{
	if ( !Shader || !Source || Source->GetDesc().Format != ERenderTargetFormat::Color8 )
	{
		return false;
	}
	// 表示用の画素を見た目の明るさのまま補間し、画像の反対側は参照しない。
	Draw.Culling( EDrawCulling::None );
	Draw.Blend( EDrawBlend::Opaque, 255 );
	Draw.Filter( EDrawFilter::Bilinear );
	Draw.TextureAddress( EDrawTextureAddress::Clamp );
	// シェーダーの画素間隔と揃えるため、入力と同じ寸法で描く。
	const FRenderTargetDesc& Desc = Source->GetDesc();
	const bool bRecorded = Draw.UsePixelShader( Shader ) && Draw.ShaderTexture( 0, Source ) && Draw.ShaderRect( X, Y, static_cast<float32>( Desc.Width ), static_cast<float32>( Desc.Height ) );
	Draw.StopUsingShaderTexture( 0 );
	Draw.StopUsingPixelShader();
	return bRecorded;
}
