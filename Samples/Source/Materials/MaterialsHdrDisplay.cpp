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
	// HDR 表示のピクセルシェーダーを作る。失敗時は入口名とコンパイル結果を記録する。
	TSharedPtr<CShader> CompileShader( const FString& Path, const char* Entry )
	{
		// 失敗理由を開発ログへ渡す。
		FString Error;
		TSharedPtr<CShader> Shader = CShader::CompileFile( EShaderStage::Pixel, Path, Entry, &Error, "5_0" );
		if ( !Shader )
		{
			LOG( LogMaterialsHdr, Warning, "%s: %s", Entry, *Error );
		}
		return Shader;
	}

	// 入力を別の画像へ全面描画する。失敗時もシェーダーと描画先を閉じる。
	bool RecordPass( FDrawContext& Draw, const TSharedPtr<CShader>& Shader, const TSharedPtr<CRenderTarget>& Source, const TSharedPtr<CRenderTarget>& Target, const FVector4& Params, EDrawBlend Blend, const TSharedPtr<CRenderTarget>& AutoExposure = {}, const TSharedPtr<CRenderTarget>& Bloom = {}, EDrawFilter Filter = EDrawFilter::Nearest )
	{
		if ( !Draw.PushTarget( Target ) )
		{
			return false;
		}
		Draw.Culling( EDrawCulling::None );
		Draw.Blend( Blend, 255 );
		Draw.Filter( Filter );
		Draw.TextureAddress( EDrawTextureAddress::Clamp );
		// 現在の描画先を覆う寸法。縮小段ごとに変わる。
		const FRenderTargetDesc& Desc = Target->GetDesc();
		// スロット 2 は露出倍率、スロット 3 はにじみ画像。使うパスだけ束縛する。
		const bool bRecorded = Draw.UsePixelShader( Shader ) && Draw.ShaderTexture( 0, Source ) && ( !AutoExposure || Draw.ShaderTexture( 2, AutoExposure ) ) && ( !Bloom || Draw.ShaderTexture( 3, Bloom ) ) && Draw.ShaderConstants( EShaderStage::Pixel, 4, Params ) && Draw.ShaderRect( 0.0f, 0.0f, static_cast<float32>( Desc.Width ), static_cast<float32>( Desc.Height ) );
		if ( Bloom )
		{
			Draw.StopUsingShaderTexture( 3 );
		}
		if ( AutoExposure )
		{
			Draw.StopUsingShaderTexture( 2 );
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
	Display = CompileShader( Path.GetValue(), "HdrDisplayPS" );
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

	// 表示変換と同じ寸法で、輪郭を滑らかにした結果を保持する。
	const TOptional<FString> AntialiasPath = Assets.ResolvePath( "Engine:/Shaders/DX12/Fxaa.hlsl" );
	if ( AntialiasPath.IsSet() )
	{
		AntialiasShader = CompileShader( AntialiasPath.GetValue(), "FxaaPS" );
		if ( AntialiasShader )
		{
			AntialiasTarget = Assets.CreateRenderTarget( "materials-hdr-fxaa", Desc );
		}
	}

	InitializeExposure( Assets, Path.GetValue() );
	DisplayBloom = CompileShader( Path.GetValue(), "HdrDisplayBloomPS" );
	ExtractBloom = CompileShader( Path.GetValue(), "HdrBloomBrightPS" );
	DownsampleBloom = CompileShader( Path.GetValue(), "HdrBloomDownPS" );
	UpsampleBloom = CompileShader( Path.GetValue(), "HdrBloomUpPS" );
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

void CMaterialsHdrDisplay::InitializeExposure( CAssetSubsystem& Assets, const FString& Path )
{
	MeasureExposure = CompileShader( Path, "HdrExposureMeasurePS" );
	AdaptExposure = CompileShader( Path, "HdrExposureAdaptPS" );
	StoreExposure = CompileShader( Path, "HdrExposureHistoryPS" );
	if ( !MeasureExposure || !AdaptExposure || !StoreExposure )
	{
		return;
	}

	// 16 x 16 の測定画像は、対数輝度の和とサンプル数の両方を保持する。
	FRenderTargetDesc Desc;
	Desc.Width = ExposureGridSize;
	Desc.Height = ExposureGridSize;
	Desc.bDepth = false;
	Desc.Format = ERenderTargetFormat::Float16;
	TSharedPtr<CRenderTarget> Measurements = Assets.CreateRenderTarget( "materials-hdr-exposure-measurements", Desc );
	// 現在と前回の倍率には、32 ビット浮動小数点を 1 成分だけ使う。
	Desc.Width = 1;
	Desc.Height = 1;
	Desc.Channels = 1;
	Desc.Format = ERenderTargetFormat::Float32;
	TSharedPtr<CRenderTarget> Current = Assets.CreateRenderTarget( "materials-hdr-exposure-current", Desc );
	TSharedPtr<CRenderTarget> History = Assets.CreateRenderTarget( "materials-hdr-exposure-history", Desc );
	if ( !Measurements || !Current || !History )
	{
		LOG( LogMaterialsHdr, Warning, "HDR auto exposure target allocation failed" );
		return;
	}
	ExposureMeasurements = MoveTemp( Measurements );
	CurrentExposure = MoveTemp( Current );
	ExposureHistory = MoveTemp( History );
}

bool CMaterialsHdrDisplay::RecordExposure( FDrawContext& Draw, const TSharedPtr<CRenderTarget>& Scene, const FSceneExposure& Exposure, float32 DeltaSeconds, bool bResetExposure ) const
{
	// 極端に大きな経過時間と倍率を抑え、休止からの復帰でも有効な値を渡す。
	const float32 Seconds = NMath::IsFinite( DeltaSeconds ) ? NMath::Clamp( DeltaSeconds, 0.0f, 1.0f ) : 0.0f;
	const float32 Rate = bResetExposure ? -1.0f : 1.0f - NMath::Exp( -Seconds * Exposure.AutoSpeed );
	const float32 MinMultiplier = NMath::Pow( 2.0f, NMath::Clamp( Exposure.AutoMinEv, FSceneExposure::MinEv, FSceneExposure::MaxEv ) );
	const float32 MaxMultiplier = NMath::Pow( 2.0f, NMath::Clamp( Exposure.AutoMaxEv, FSceneExposure::MinEv, FSceneExposure::MaxEv ) );
	// 目標輝度、倍率の上下限、時間に応じた追従率を渡す。
	const FVector4 AdaptParams( Exposure.AutoKey, MinMultiplier, MaxMultiplier, Rate );
	const FVector4 UnusedParams( 0.0f, 0.0f, 0.0f, 0.0f );
	// 履歴の読み書き先を分け、前回が不要なときは履歴への参照も省く。
	const TSharedPtr<CRenderTarget> Previous = bResetExposure ? TSharedPtr<CRenderTarget>() : ExposureHistory;
	return RecordPass( Draw, MeasureExposure, Scene, ExposureMeasurements, UnusedParams, EDrawBlend::Opaque ) && RecordPass( Draw, AdaptExposure, ExposureMeasurements, CurrentExposure, AdaptParams, EDrawBlend::Opaque, Previous ) && RecordPass( Draw, StoreExposure, CurrentExposure, ExposureHistory, UnusedParams, EDrawBlend::Opaque );
}

bool CMaterialsHdrDisplay::RecordBloom( FDrawContext& Draw, const TSharedPtr<CRenderTarget>& Scene, float32 Exposure, float32 Threshold, const TSharedPtr<CRenderTarget>& AutoExposure ) const
{
	// 最初の半解像度へ、露出を掛けてからしきい値を超える成分を取り出す。
	const FVector4 BrightParams( Exposure, Threshold, 0.0f, AutoExposure ? 1.0f : 0.0f );
	if ( !RecordPass( Draw, ExtractBloom, Scene, BloomTargets[0], BrightParams, EDrawBlend::Opaque, AutoExposure ) )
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

bool CMaterialsHdrDisplay::Record( FDrawContext& Draw, const TSharedPtr<CRenderTarget>& Scene, const FSceneExposure& Exposure, float32 DeltaSeconds, bool bResetExposure, float32 Saturation, const FSceneBloom& Bloom ) const
{
	// 計測できた倍率はにじみと表示で共有する。失敗したフレームは固定の補正だけを使う。
	const bool bAuto = Exposure.Mode == ESceneExposureMode::Auto && CanAdaptExposure() && Exposure.IsValid() && RecordExposure( Draw, Scene, Exposure, DeltaSeconds, bResetExposure );
	const TSharedPtr<CRenderTarget> AutoExposure = bAuto ? CurrentExposure : TSharedPtr<CRenderTarget>();
	const float32 Compensation = Exposure.GetMultiplier();
	// にじみが不要なフレームと、にじみの記録に失敗したフレームは、表示変換だけを行う。
	const bool bBloom = Bloom.bEnabled && Bloom.Intensity > 0.0f && CanBloom() && RecordBloom( Draw, Scene, Compensation, Bloom.Threshold, AutoExposure );
	const FVector4 Params( Compensation, Saturation, Bloom.Intensity, bAuto ? 1.0f : 0.0f );
	return bBloom ? RecordPass( Draw, DisplayBloom, Scene, Output, Params, EDrawBlend::Opaque, AutoExposure, BloomTargets[0] ) : RecordPass( Draw, Display, Scene, Output, Params, EDrawBlend::Opaque, AutoExposure );
}

const TSharedPtr<CRenderTarget>& CMaterialsHdrDisplay::RecordAntialiasing( FDrawContext& Draw, bool bEnabled ) const
{
	if ( !bEnabled || !CanAntialias() )
	{
		return Output;
	}
	// FXAA のテクセル間の読み取りには、線形補間を使う。
	const FVector4 UnusedParams( 0.0f, 0.0f, 0.0f, 0.0f );
	return RecordPass( Draw, AntialiasShader, Output, AntialiasTarget, UnusedParams, EDrawBlend::Opaque, {}, {}, EDrawFilter::Bilinear ) ? AntialiasTarget : Output;
}
