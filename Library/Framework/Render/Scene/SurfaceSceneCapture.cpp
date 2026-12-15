// SPDX-License-Identifier: MIT
#include "SurfaceSceneCapture.h"
#include "WorldReflectionCapture.h"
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

TSharedPtr<CMaterialSceneDepth> CSurfaceSceneCapture::PrepareGlassDepth( CAssetSubsystem& Assets, const CRenderTarget& View )
{
	const auto& Desc = View.GetDesc(); // 水面の画素と同じ位置を参照する。
	if ( !GlassDepth || GlassDepth->GetWidth() != Desc.Width || GlassDepth->GetHeight() != Desc.Height )
	{
		GlassDepth = CMaterialSceneDepth::Create( Assets, View.GetPath() + FString::Printf( ".GlassDepth.%dx%d", Desc.Width, Desc.Height ), Desc.Width, Desc.Height );
	}
	return GlassDepth;
}

TSharedPtr<CRenderTarget> CSurfaceSceneCapture::RecordReflection( FDrawContext& Draw, CAssetSubsystem& Assets, const CRenderTarget& View, const FVector3& Origin, float32 FarPlane, float32 Time, uint32 Revision, const TCallable<bool( const FCamera&, int32 )>& DrawScene )
{
	constexpr float32 UpdateInterval = 0.2f; // カメラの向きは毎フレーム反映し、周囲の撮影は毎秒五回までに抑える。
	if ( ReflectionAtlas && Revision == ReflectionRevision && Time >= ReflectionTime && Time - ReflectionTime < UpdateInterval && ( Origin - ReflectionOrigin ).LengthSquared() < 0.0001f )
	{
		return ReflectionAtlas;
	}
	if ( !Reflection )
	{
		Reflection = MakeShared<CWorldReflectionCapture>();
	}
	ReflectionAtlas = Reflection->Record( Draw, Assets, View, Origin, FarPlane, DrawScene );
	ReflectionOrigin = Origin;
	ReflectionTime = Time;
	ReflectionRevision = Revision;
	return ReflectionAtlas;
}

bool CSurfaceSceneCapture::RecordDepth( FDrawContext& Draw, const CRenderTarget& Owner, float32 NearPlane, float32 FarPlane, bool bOrthographic ) const
{
	if ( !Owner.GetDesc().bDepth || !( FarPlane > NearPlane && FarPlane > 0.0f && ( bOrthographic || NearPlane > 0.0f ) ) )
	{
		return false;
	}
	return Convert( Draw, Owner, Depth, DepthPixel, FVector4( NearPlane, FarPlane, bOrthographic ? 1.0f : 0.0f, 0.0f ), true );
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
