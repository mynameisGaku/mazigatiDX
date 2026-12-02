// SPDX-License-Identifier: MIT
#include "Source/Materials/MaterialsHdrDisplay.h"

#include "Library/Core/Log/Log.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Gpu/Shader.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Math/Math.h"

DEFINE_LOG_CATEGORY_STATIC( LogMaterialsHdr, Log )

namespace
{
	// 入力を別の画像へ全面描画する。失敗時もシェーダーと描画先を閉じる。
	bool RecordPass( FDrawContext& Draw, const TSharedPtr<CShader>& Shader, const TSharedPtr<CRenderTarget>& Source, const TSharedPtr<CRenderTarget>& Target, const FVector4& Params, EDrawBlend Blend, const TSharedPtr<CRenderTarget>& Bloom = {} )
	{
		if ( !Draw.PushTarget( Target ) )
		{
			return false;
		}
		Draw.Culling( EDrawCulling::None );
		Draw.Blend( Blend, 255 );
		Draw.Filter( EDrawFilter::Nearest );
		Draw.TextureAddress( EDrawTextureAddress::Clamp );
		// 現在の描画先を覆う寸法。縮小段ごとに変わる。
		const FRenderTargetDesc& Desc = Target->GetDesc();
		// スロット 3 は、にじみを合成する入口だけで使う。
		const bool bRecorded = Draw.UsePixelShader( Shader ) && Draw.ShaderTexture( 0, Source ) && ( !Bloom || Draw.ShaderTexture( 3, Bloom ) ) && Draw.ShaderConstants( EShaderStage::Pixel, 4, Params ) && Draw.ShaderRect( 0.0f, 0.0f, static_cast<float32>( Desc.Width ), static_cast<float32>( Desc.Height ) );
		if ( Bloom )
		{
			Draw.StopUsingShaderTexture( 3 );
		}
		Draw.StopUsingShaderTexture( 0 );
		Draw.StopUsingPixelShader();
		Draw.PopTarget();
		return bRecorded;
	}
}

bool CMaterialsHdrDisplay::Initialize( CAssetSubsystem& Assets, int32 Width, int32 Height )
{
	// HDR の表示と縮小に使うシェーダーの場所。
	const TOptional<FString> Path = Assets.ResolvePath( "Engine:/Shaders/DX12/SceneColor.hlsl" );
	if ( !Path.IsSet() )
	{
		return false;
	}
	// コンパイル失敗時は、エントリ名と理由を記録する。
	const auto Compile = [&Path]( const char* Entry )
	{
		FString Error;
		TSharedPtr<CShader> Shader = CShader::CompileFile( EShaderStage::Pixel, Path.GetValue(), Entry, &Error, "5_0" );
		if ( !Shader )
		{
			LOG( LogMaterialsHdr, Warning, "%s: %s", Entry, *Error );
		}
		return Shader;
	};
	Display = Compile( "HdrDisplayPS" );
	if ( !Display )
	{
		return false;
	}

	// 表示先は、ポスト処理や UI が読む 8 ビットの色だけでよい。
	FRenderTargetDesc Desc;
	Desc.Width = Width;
	Desc.Height = Height;
	Desc.bDepth = false;
	Output = Assets.CreateRenderTarget( "materials-hdr-display", Desc );
	if ( !Output )
	{
		return false;
	}

	DisplayBloom = Compile( "HdrDisplayBloomPS" );
	ExtractBloom = Compile( "HdrBloomBrightPS" );
	DownsampleBloom = Compile( "HdrBloomDownPS" );
	UpsampleBloom = Compile( "HdrBloomUpPS" );
	if ( !DisplayBloom || !ExtractBloom || !DownsampleBloom || !UpsampleBloom )
	{
		return true;
	}

	// 全段が完成してから採用する。途中で失敗した画像はローカル参照と一緒に解放する。
	TSharedPtr<CRenderTarget> Targets[NumBloomLevels];
	Desc.Format = ERenderTargetFormat::Float16;
	for ( int32 Level = 0; Level < NumBloomLevels; ++Level )
	{
		// 奇数の辺では最後の行または列も取り込む。
		Desc.Width = ( Desc.Width + 1 ) / 2;
		Desc.Height = ( Desc.Height + 1 ) / 2;
		Targets[Level] = Assets.CreateRenderTarget( FString::Printf( "materials-hdr-bloom-%d", Level ), Desc );
		if ( !Targets[Level] )
		{
			LOG( LogMaterialsHdr, Warning, "HDR bloom target allocation failed at level %d", Level );
			return true;
		}
	}
	for ( int32 Level = 0; Level < NumBloomLevels; ++Level )
	{
		BloomTargets[Level] = MoveTemp( Targets[Level] );
	}
	return true;
}

bool CMaterialsHdrDisplay::RecordBloom( FDrawContext& Draw, const TSharedPtr<CRenderTarget>& Scene, float32 Exposure, float32 Threshold ) const
{
	// 最初の半解像度へ、露出を掛けてからしきい値を超える成分を取り出す。
	const FVector4 BrightParams( Exposure, Threshold, 0.0f, 0.0f );
	if ( !RecordPass( Draw, ExtractBloom, Scene, BloomTargets[0], BrightParams, EDrawBlend::Opaque ) )
	{
		return false;
	}
	// 縮小と拡大のシェーダーは定数を使わない。
	const FVector4 UnusedParams( 0.0f, 0.0f, 0.0f, 0.0f );
	for ( int32 Level = 1; Level < NumBloomLevels; ++Level )
	{
		if ( !RecordPass( Draw, DownsampleBloom, BloomTargets[Level - 1], BloomTargets[Level], UnusedParams, EDrawBlend::Opaque ) )
		{
			return false;
		}
	}
	for ( int32 Level = NumBloomLevels - 1; Level > 0; --Level )
	{
		// 同じ画像をシェーダーから読まず、着地する段には加算合成で足す。
		if ( !RecordPass( Draw, UpsampleBloom, BloomTargets[Level], BloomTargets[Level - 1], UnusedParams, EDrawBlend::PmaAdd ) )
		{
			return false;
		}
	}
	return true;
}

bool CMaterialsHdrDisplay::Record( FDrawContext& Draw, const TSharedPtr<CRenderTarget>& Scene, float32 Exposure, float32 Saturation, const FSceneBloom& Bloom ) const
{
	// にじみが不要なフレームと、にじみの記録に失敗したフレームは、表示変換だけを行う。
	const bool bBloom = Bloom.bEnabled && Bloom.Intensity > 0.0f && CanBloom() && RecordBloom( Draw, Scene, Exposure, Bloom.Threshold );
	const FVector4 Params( Exposure, Saturation, Bloom.Intensity, 0.0f );
	return bBloom ? RecordPass( Draw, DisplayBloom, Scene, Output, Params, EDrawBlend::Opaque, BloomTargets[0] ) : RecordPass( Draw, Display, Scene, Output, Params, EDrawBlend::Opaque );
}
