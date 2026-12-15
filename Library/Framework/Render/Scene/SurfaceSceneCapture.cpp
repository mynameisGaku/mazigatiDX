// SPDX-License-Identifier: MIT
#include "SurfaceSceneCapture.h"
#include "WorldReflectionCapture.h"
#include "Library/Framework/Material/MaterialHlsl.h"
#include "Library/Framework/Material/Material.h"
#include "Library/Framework/Material/MaterialSceneDepth.h"

#include "Library/Core/Interfaces/Render/IRenderTextureResources.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Gpu/Shader.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "MazigatiEngineShaderSources.generated.h"

namespace
{
	// 編集時の適用判定と実際の描画で同じ画像形式を要求する。
	bool QueryInputs( bool bNeedsDepth, bool bNeedsColor, FRenderTargetCapabilities& Caps )
	{
		auto* Resources = GetAppSubsystem<IRenderTextureResources>(); // 名前ではなく起動中の描画実装の対応形式で判定する。
		return Resources && Resources->GetRenderTargetCapabilities( Caps ) && ( !bNeedsDepth || ( Caps.bR32FloatRenderTarget && Caps.bReadableDepthD32 ) ) && ( !bNeedsColor || Caps.bRGBA16FRenderTarget );
	}

	// シェーダーから読む位置と書き先の画素が一対一で対応するか。
	bool Matches( const TSharedPtr<CRenderTarget>& Image, const FRenderTargetDesc& View )
	{
		return Image && Image->GetDesc().Width == View.Width && Image->GetDesc().Height == View.Height;
	}

	// 一枚の色または深度を変換する。半透明の合成途中で呼び出しても面と合成の設定を持ち越さない。
	bool Convert( FDrawContext& Draw, const CRenderTarget& Source, const TSharedPtr<CRenderTarget>& Target, const TSharedPtr<CShader>& Pixel, const FVector4& Settings, bool bDepth )
	{
		const auto& Desc = Source.GetDesc(); // 同じ座標の一画素だけを読む。
		if ( !Pixel || !Matches( Target, Desc ) || Desc.MultiSamples > 1 || &Source == Target.Get() || !Draw.PushTarget( Target ) )
		{
			return false;
		}
		const FBlendState Blend = Draw.GetBlendState(); // 呼び出し元の独自の合成も復元する。
		const EDrawCulling Culling = Draw.GetCulling(); // 反転した形状に続く場合も矩形を描く。
		Draw.Blend( EDrawBlend::Opaque );
		Draw.Depth( FDepthState::Disabled() );
		Draw.Culling( EDrawCulling::None );
		const bool bBound = bDepth ? Draw.ShaderTargetDepth( 0, Source.GetImageHandle() ) : Draw.ShaderTexture( 0, Source.GetImageHandle() ); // 書き先とは異なる画像だけを読む。
		const bool bRecorded = bBound && Draw.UsePixelShader( Pixel ) && Draw.ShaderConstants( EShaderStage::Pixel, 4, Settings ) && Draw.ShaderRect( 0.0f, 0.0f, static_cast<float32>( Desc.Width ), static_cast<float32>( Desc.Height ) ); // 全画面を一度で変換する。
		Draw.StopUsingShaderTexture( 0 );
		Draw.StopUsingPixelShader();
		Draw.PopTarget();
		Draw.Culling( Culling );
		Draw.SetBlendState( Blend );
		return bRecorded;
	}
}

bool CSurfaceSceneCapture::SupportsInputs( bool bNeedsDepth, bool bNeedsColor )
{
	FRenderTargetCapabilities Caps; // この時点では画像を確保しない。
	return ( !bNeedsDepth && !bNeedsColor ) || QueryInputs( bNeedsDepth, bNeedsColor, Caps );
}

bool CSurfaceSceneCapture::Prepare( CAssetSubsystem& Assets, const CRenderTarget& View, bool bNeedsDepth, bool bNeedsColor, FString* OutMessage )
{
	const auto& Source = View.GetDesc(); // 背景画像は同じ画面内で共有する。
	const bool bConvertColor = Source.Format == ERenderTargetFormat::Color8; // RGBA16F 同士なら形式変換が要らない。
	if ( !IsInGameThread() || Source.MultiSamples > 1 || ( bNeedsColor && ( Source.Channels != 4 || ( !bConvertColor && Source.Format != ERenderTargetFormat::Float16 ) ) ) )
	{
		return false;
	}
	const bool bNewDepth = bNeedsDepth && !Matches( Depth, Source ); // 画面サイズの変化もここで扱う。
	const bool bNewColor = bNeedsColor && !Matches( Color, Source ); // 水だけなら色画像は用意しない。
	if ( !bNewDepth && !bNewColor && !( bNeedsColor && bConvertColor && !ColorPixel ) )
	{
		return true;
	}

	FRenderTargetCapabilities Caps; // 対応形式と色の変換方法をまとめて取得する。
	if ( !QueryInputs( bNeedsDepth, bNeedsColor, Caps ) )
	{
		if ( OutMessage )
		{
			*OutMessage = "Unsupported surface color or depth format.";
		}
		return false;
	}
	CSurfaceSceneCapture Next = *this; // 一部の確保に失敗しても準備済みの入力を壊さない。
	Next.bDecodeSRGB = Caps.bSceneLinear3D;
	FRenderTargetDesc Desc = Source; // 読み出し専用の入力には別の深度を持たせない。
	Desc.bDepth = false;
	const FString Name = View.GetPath() + FString::Printf( ".Surface.%dx%d", Source.Width, Source.Height ); // 小窓や別のビューと画像を混ぜない。
	if ( bNewDepth )
	{
		Desc.Format = ERenderTargetFormat::Float32;
		Desc.Channels = 1;
		Desc.bAlpha = false;
		Next.Depth = Assets.CreateRenderTarget( Name + ".Depth", Desc );
		if ( !Next.DepthPixel )
		{
			Next.DepthPixel = CShader::Compile( EShaderStage::Pixel, NEngineShaderSources::Material_SurfaceSceneCapture, "ReadDepth", OutMessage );
		}
		if ( !Next.Depth || !Next.DepthPixel )
		{
			return false;
		}
	}
	if ( bNewColor )
	{
		Desc.Format = ERenderTargetFormat::Float16;
		Desc.Channels = 4;
		Desc.bAlpha = true;
		Next.Color = Assets.CreateRenderTarget( Name + ".Color", Desc );
		if ( !Next.Color )
		{
			return false;
		}
	}
	if ( bNeedsColor && bConvertColor && !Next.ColorPixel )
	{
		Next.ColorPixel = CShader::Compile( EShaderStage::Pixel, NEngineShaderSources::Material_SurfaceSceneCapture, "ReadColor", OutMessage );
		if ( !Next.ColorPixel )
		{
			return false;
		}
	}
	*this = MoveTemp( Next );
	return true;
}

TSharedPtr<CMaterialSceneDepth> CSurfaceSceneCapture::BeginGlassLayer( FDrawContext& Draw, CAssetSubsystem& Assets, const CRenderTarget& View, const FMaterialSceneState& Scene, int32 Slot, const TSharedPtr<CRenderTarget>& Previous )
{
	const auto& Desc = View.GetDesc(); // 水面の画素と同じ位置を参照する。
	if ( Slot < 0 || Slot >= 2 || !Matches( Previous, Desc ) )
	{
		return nullptr;
	}
	auto& Layer = GlassDepth[Slot]; // 一つ前の画像を読みながら別の画像へ書く。
	if ( !Layer || Layer->GetWidth() != Desc.Width || Layer->GetHeight() != Desc.Height )
	{
		Layer = CMaterialSceneDepth::Create( Assets, View.GetPath() + FString::Printf( ".GlassDepth.%dx%d.%d", Desc.Width, Desc.Height, Slot ), Desc.Width, Desc.Height );
	}
	if ( !GlassLayerPixel )
	{
		GlassLayerPixel = CShader::Compile( EShaderStage::Pixel, NMaterialHlsl::GetSurfaceSceneDepthPixelSource(), "PeelGlass", nullptr );
	}
	auto Reversed = Scene; // この記録だけクリップ座標の z を w - z にし、通常の深度比較で奥の面を選ぶ。
	for ( int32 Row = 0; Row < 4; ++Row )
	{
		Reversed.ViewProjection.m[Row][2] = Scene.ViewProjection.m[Row][3] - Scene.ViewProjection.m[Row][2];
	}
	if ( !Layer || !GlassLayerPixel || Previous.Get() == Layer->GetTarget().Get() || !Layer->Begin( Draw, Reversed ) )
	{
		return nullptr;
	}
	Draw.Clear( FColor32::Black );
	if ( !Draw.ShaderTexture( 0, Previous ) || !Draw.UsePixelShader( GlassLayerPixel ) )
	{
		Draw.StopUsingShaderTexture( 0 );
		Layer->End( Draw );
		return nullptr;
	}
	return Layer;
}

CWorldReflectionCapture& CSurfaceSceneCapture::GetReflections()
{
	if ( !Reflection )
	{
		Reflection = MakeShared<CWorldReflectionCapture>();
	}
	return *Reflection;
}

bool CSurfaceSceneCapture::RecordDepth( FDrawContext& Draw, const CRenderTarget& Owner, float32 NearPlane, float32 FarPlane, bool bOrthographic ) const
{
	if ( !Owner.GetDesc().bDepth || !( FarPlane > NearPlane && FarPlane > 0.0f && ( bOrthographic || NearPlane > 0.0f ) ) )
	{
		return false;
	}
	return Convert( Draw, Owner, Depth, DepthPixel, FVector4( NearPlane, FarPlane, bOrthographic ? 1.0f : 0.0f, 0.0f ), true );
}

bool CSurfaceSceneCapture::RecordLinearLayers( FDrawContext& Draw, const CRenderTarget& View, const TCallable<bool( const CRenderTarget& )>& Record )
{
	if ( !Record )
	{
		return false;
	}
	const auto& Desc = View.GetDesc(); // HDR の描画先や互換表示はそのまま使う。
	if ( !bDecodeSRGB || Desc.Format != ERenderTargetFormat::Color8 )
	{
		return Record( View );
	}
	if ( !Matches( LinearLayers, Desc ) )
	{
		auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // カメラごとに同じ一枚を書き換えて使う。
		if ( !Assets || !Matches( Color, Desc ) )
		{
			return false;
		}
		const FString Name = View.GetPath() + FString::Printf( ".Surface.%dx%d.Layers", Desc.Width, Desc.Height ); // 色の写しとは別の書き先。
		LinearLayers = Assets->CreateRenderTarget( Name, Color->GetDesc() );
	}
	if ( !CompositeVertex )
	{
		CompositeVertex = CShader::Compile( EShaderStage::Vertex, NEngineShaderSources::Material_SurfaceSceneCapture, "CompositeVertex" );
	}
	if ( !CompositePixel )
	{
		CompositePixel = CShader::CompileSceneLinearPixel( NEngineShaderSources::Material_SurfaceSceneCapture, "CompositePixel" );
	}
	if ( !LinearLayers || !CompositeVertex || !CompositePixel || !Convert( Draw, View, LinearLayers, ColorPixel, FVector4( 0.0f, 0.0f, 1.0f, 1.0f ), false ) )
	{
		return false;
	}
	if ( !Draw.PushTargetWithDepth( LinearLayers->GetImageHandle(), View.GetImageHandle() ) )
	{
		return false;
	}
	Draw.Depth( FDepthState::ReadOnly() );
	const bool bComplete = Record( *LinearLayers ); // すべての層で同じ不透明面の深度を使う。
	Draw.PopTarget();
	if ( !bComplete )
	{
		return false;
	}
	const auto Blend = Draw.GetBlendState(); // 合成済みの色を二度混ぜないよう、転送中だけ上書きする。
	const auto Culling = Draw.GetCulling(); // 鏡映した配置の直後でも画面を覆う。
	Draw.Blend( EDrawBlend::Opaque );
	Draw.Depth( FDepthState::Disabled() );
	Draw.Culling( EDrawCulling::None );
	FShaderVertex3D Triangle[3]; // 画面の対角線に沿った補間の継ぎ目を作らない。
	Triangle[0].Position = FVector3( -1.0f, -1.0f, 0.0f );
	Triangle[1].Position = FVector3( -1.0f, 3.0f, 0.0f );
	Triangle[2].Position = FVector3( 3.0f, -1.0f, 0.0f );
	const bool bCopied = Draw.ShaderTexture( 0, LinearLayers ) && Draw.UseVertexShader( CompositeVertex ) && Draw.UsePixelShader( CompositePixel ) && Draw.PrimitiveShader3D( Triangle, 3, EDrawPrimitive::Triangles ); // 3D の線形色として元の視点へ戻す。
	Draw.StopUsingShaderTexture( 0 );
	Draw.StopUsingVertexShader();
	Draw.StopUsingPixelShader();
	Draw.Culling( Culling );
	Draw.SetBlendState( Blend );
	Draw.Depth( FDepthState::ReadOnly() );
	return bCopied;
}

bool CSurfaceSceneCapture::RecordColor( FDrawContext& Draw, const CRenderTarget& View ) const
{
	const auto& Desc = View.GetDesc(); // 形式が違う画像間の直接コピーを避ける。
	if ( Desc.Format == ERenderTargetFormat::Color8 )
	{
		return Convert( Draw, View, Color, ColorPixel, FVector4( 0.0f, 0.0f, 0.0f, bDecodeSRGB ? 1.0f : 0.0f ), false );
	}
	if ( !Matches( Color, Desc ) || Desc.Format != ERenderTargetFormat::Float16 || Desc.MultiSamples > 1 || Desc.Channels != 4 || Color.Get() == &View )
	{
		return false;
	}
	const int32 Before = Draw.GetNumWords(); // 命令が拒否された場合は以前の画像を読まない。
	Draw.CopyScreen( 0, 0, Desc.Width, Desc.Height, Color );
	return Draw.GetNumWords() != Before;
}
