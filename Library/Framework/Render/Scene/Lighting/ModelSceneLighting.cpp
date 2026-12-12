// SPDX-License-Identifier: MIT
#include "ModelSceneLighting.h"
#include "Library/Framework/Render/Deferred/DeferredShaders.h"
#include "Library/Framework/Render/Deferred/GBuffer.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/LightCulling/LightCullingShaders.h"
#include "Library/Framework/Render/State/Lighting.h"
#include "MazigatiEngineShaderSources.generated.h"

namespace
{
	constexpr int32 ListTextureSlot = 4; // G-buffer の t0～t3 とモデルの拡散画像 t0 に重ねない。
	constexpr int32 ViewSlot = 13; // 生成材質の b4～b6 と切り抜きの b12 を避けた照明用の定数。
	constexpr int32 FirstLightSlot = 7; // 以下、位置・向き・減衰・拡散色・環境色の順。

	// ModelLighting.hlsli の ModelLightingView にそのまま渡す値。
	struct FModelLightingView
	{
		FVector4 Ambient; // シーン環境色と、方向光の数。
		FVector4 Grid; // タイル幅と一覧の寸法。
		FVector4 Depth; // カメラの Near・Far とライトの総数。
	};

	// ライトごとの項目を分離し、どの配列も描画命令の定数バッファ上限に収める。
	struct FModelLightArrays
	{
		FVector4 Positions[CModelSceneLighting::MaxLights]; // 位置と距離。
		FVector4 Directions[CModelSceneLighting::MaxLights]; // 向きと外角。
		FVector4 Attenuations[CModelSceneLighting::MaxLights]; // 減衰の三つの係数と内角。
		FVector4 Colors[CModelSceneLighting::MaxLights]; // 拡散色。
		FVector4 Ambients[CModelSceneLighting::MaxLights]; // 環境色。
	};
	static_assert( sizeof( FModelLightingView ) == 48 );
	static_assert( sizeof( FModelLightArrays::Positions ) <= NDrawShader::MaxConstantBytes );
}

FString CModelSceneLighting::GetLightingSource( bool bClustered, int32 ListSlot )
{
	FString Common = FString::Printf( "#define MODEL_SCENE_MAX_LIGHTS %d\n#define MODEL_SCENE_CLUSTERED %d\n", MaxLights, bClustered ? 1 : 0 ); // C++ と HLSL の配列長と処理をそろえる。
	if ( bClustered )
	{
		Common += FString::Printf( "#define TILE_LIGHTS_REGISTER t%d\n", ListSlot );
		Common += NLightCullingShaders::GetTileLightListSource();
	}
	Common += "\n";
	Common += NEngineShaderSources::ModelScene_ModelLighting;
	return Common;
}

bool CModelSceneLighting::Initialize( CAssetSubsystem& Assets, const FString& Name, const FCameraViewport& InViewport, bool bClustered, bool bDeferred, FString* OutMessage )
{
	if ( OutMessage )
	{
		*OutMessage = FString();
	}
	if ( !InViewport.IsValid() || InViewport.Width > FPixelImage::MaxSize || InViewport.Height > FPixelImage::MaxSize )
	{
		if ( OutMessage )
		{
			*OutMessage = "The model lighting viewport exceeds the render target limits.";
		}
		return false;
	}
	CModelSceneLighting Next; // すべての準備が成功してから既存のビューと入れ替える。
	Next.Viewport = InViewport;
	Next.Grid.NumDepthSlices = 16;
	const FString Common = FString( NEngineShaderSources::Material_SubstrateFunctions ) + "\n" + GetLightingSource( bClustered, ListTextureSlot ); // 標準材質と同じ反射式とライト一覧を使う。
	if ( bDeferred )
	{
		const FString Source = Common + "\n" + NDeferredShaders::GetGBufferReadSource() + "\n" + NEngineShaderSources::ModelScene_ModelDeferred; // G-buffer の位置復元も既存パスと共有する。
		Next.DeferredPixel = CShader::Compile( EShaderStage::Pixel, Source, "main", OutMessage );
		if ( !Next.DeferredPixel )
		{
			return false;
		}
	}
	const FString Surface = Common + "\n" + NDeferredShaders::GetStaticModelInterfaceSource() + "\n" + NEngineShaderSources::ModelScene_ModelForward; // 半透明面もこのビューの光の一覧で照らす。
	Next.ForwardSolid = CShader::Compile( EShaderStage::Pixel, FString( "#define STATIC_MODEL_TEXTURED 0\n" ) + Surface, "main", OutMessage );
	if ( !Next.ForwardSolid )
	{
		return false;
	}
	Next.ForwardTextured = CShader::Compile( EShaderStage::Pixel, FString( "#define STATIC_MODEL_TEXTURED 1\n" ) + Surface, "main", OutMessage );
	if ( !Next.ForwardTextured )
	{
		return false;
	}
	Next.ForwardMasked = CShader::Compile( EShaderStage::Pixel, FString( "#define STATIC_MODEL_TEXTURED 1\n#define STATIC_MODEL_MASKED 1\n" ) + Surface, "main", OutMessage );
	if ( !Next.ForwardMasked )
	{
		return false;
	}
	if ( bClustered && !Next.Builder.Create( Assets, Name, InViewport, Next.Grid ) )
	{
		if ( OutMessage )
		{
			*OutMessage = "Could not create the clustered model light list or its shader.";
		}
		return false;
	}
	*this = MoveTemp( Next );
	return true;
}

FShaderHandle CModelSceneLighting::GetForwardPixel( bool bTextured, bool bTranslucent, bool bMasked ) const
{
	if ( DeferredPixel && !bTranslucent )
	{
		return FShaderHandle();
	}
	const auto& Pixel = bMasked ? ForwardMasked : ( bTextured ? ForwardTextured : ForwardSolid ); // この材質範囲の入口。
	return Pixel ? Pixel->GetShaderHandle() : FShaderHandle();
}

bool CModelSceneLighting::BindLightList( FDrawContext& Draw ) const
{
	return !Builder.IsValid() || Draw.ShaderTexture( ListTextureSlot, Builder.GetTexture() );
}

bool CModelSceneLighting::RecordLights( FDrawContext& Draw, const FCamera& Camera, const FLight* Lights, int32 NumLights, const FColor& Ambient, FGpuTimestampHandle LightListQuery, bool bBuildLightList ) const
{
	if ( ( !ForwardSolid && !DeferredPixel ) || !Camera.IsValid() || Camera.Projection != ECameraProjection::Perspective || NumLights < 0 || NumLights > MaxLights || ( NumLights > 0 && !Lights ) )
	{
		return false;
	}
	if ( !NMath::IsFinite( Ambient.r ) || !NMath::IsFinite( Ambient.g ) || !NMath::IsFinite( Ambient.b ) )
	{
		return false;
	}
	int32 NumDirectional = 0; // 先に方向光の範囲を確定し、局所光の番号を揃える。
	for ( int32 Index = 0; Index < NumLights; ++Index )
	{
		const FLight& Light = Lights[Index]; // 今回の記録で参照する元ライト。
		if ( !Light.IsValid() || ( Light.Type != EDrawLightType::Point && !NMath::IsFinite( Light.Direction.Length() ) ) )
		{
			return false;
		}
		if ( Light.Type == EDrawLightType::Directional )
		{
			++NumDirectional;
		}
	}
	FModelLightArrays Data; // 光源のある範囲だけを記録する。
	FCullLight LocalLights[MaxLights]; // 一覧の番号はこの配列の添字。
	int32 DirectionIndex = 0; // 次に記録する方向光の位置。
	int32 LocalIndex = 0; // 次に記録する点・スポットライトの位置。
	for ( int32 Index = 0; Index < NumLights; ++Index )
	{
		const FLight& Light = Lights[Index]; // 元の順序は光源の種類ごとに保つ。
		const bool bDirectional = Light.Type == EDrawLightType::Directional; // すべての区画で照らすか。
		const bool bSpot = Light.Type == EDrawLightType::Spot; // 円錐の境界を必要とするか。
		if ( !bDirectional && bBuildLightList && Builder.IsValid() && !FCullLight::FromLight( Light, LocalLights[LocalIndex] ) )
		{
			return false;
		}
		const int32 Slot = bDirectional ? DirectionIndex++ : NumDirectional + LocalIndex++; // シェーダーが参照する番号。
		const FVector3 Axis = bDirectional || bSpot ? Light.Direction.Normalized() : FVector3::Zero; // 点の光に向きはない。
		Data.Positions[Slot] = bDirectional ? FVector4() : FVector4( Light.Position, Light.Range );
		Data.Directions[Slot] = FVector4( Axis, bSpot ? NMath::Cos( Light.OuterAngle * 0.5f ) : -2.0f );
		Data.Attenuations[Slot] = bDirectional ? FVector4() : FVector4( Light.ConstantAttenuation, Light.LinearAttenuation, Light.QuadraticAttenuation, bSpot ? NMath::Cos( Light.InnerAngle * 0.5f ) : 0.0f );
		Data.Colors[Slot] = FVector4( Light.Diffuse.r, Light.Diffuse.g, Light.Diffuse.b, 0.0f );
		Data.Ambients[Slot] = FVector4( Light.Ambient.r, Light.Ambient.g, Light.Ambient.b, 0.0f );
	}
	if ( Builder.IsValid() )
	{
		if ( bBuildLightList && !Builder.Record( Draw, Camera, LocalLights, LocalIndex, LightListQuery ) )
		{
			return false;
		}
		if ( !BindLightList( Draw ) )
		{
			return false;
		}
	}
	FModelLightingView View; // ビューの境界は一覧生成と同じ値を使う。
	View.Ambient = FVector4( Ambient.r, Ambient.g, Ambient.b, static_cast<float32>( NumDirectional ) );
	View.Grid = FVector4( static_cast<float32>( Grid.TileSize ), static_cast<float32>( Grid.MaxLightsPerTile / CTileLightGrid::LightsPerTexel ), static_cast<float32>( ( Viewport.Height + Grid.TileSize - 1 ) / Grid.TileSize ), static_cast<float32>( Grid.NumDepthSlices ) );
	View.Depth = FVector4( Camera.Near, Camera.Far, static_cast<float32>( NumLights ), 0.0f );
	if ( !Draw.ShaderConstants( EShaderStage::Pixel, ViewSlot, View ) )
	{
		return false;
	}
	const int32 Bytes = NMath::Max( 1, NumLights ) * static_cast<int32>( sizeof( FVector4 ) ); // 空のシーンでも先頭のゼロを置き、前の値を外す。
	const FVector4* const Arrays[] = { Data.Positions, Data.Directions, Data.Attenuations, Data.Colors, Data.Ambients }; // b7～b11。
	int32 Slot = FirstLightSlot; // 次に記録する配列の定数スロット。
	for ( const FVector4* Array : Arrays )
	{
		if ( !Draw.ShaderConstants( EShaderStage::Pixel, Slot++, Array, Bytes ) )
		{
			return false;
		}
	}
	return true;
}

bool CModelSceneLighting::RecordDeferred( FDrawContext& Draw, const CGBuffer& GBuffer, const FCamera& Camera ) const
{
	FGBufferView View; // 描画に使ったカメラから深度を世界位置に戻す。
	if ( !DeferredPixel || GBuffer.GetWidth() != Viewport.Width || GBuffer.GetHeight() != Viewport.Height || !FGBufferView::Make( Camera, Viewport, View ) || !GBuffer.UseForLighting( Draw ) )
	{
		return false;
	}
	if ( !Draw.ShaderConstants( EShaderStage::Pixel, CGBuffer::ViewConstantSlot, View ) || !Draw.UsePixelShader( DeferredPixel ) )
	{
		return false;
	}
	const bool bRecorded = Draw.ShaderRect( 0.0f, 0.0f, static_cast<float32>( Viewport.Width ), static_cast<float32>( Viewport.Height ) ); // 深度が空の画素は背景を残す。
	Draw.StopUsingPixelShader();
	for ( int32 Slot = 0; Slot < CGBuffer::NumTargets; ++Slot )
	{
		Draw.StopUsingShaderTexture( Slot );
	}
	return bRecorded;
}
