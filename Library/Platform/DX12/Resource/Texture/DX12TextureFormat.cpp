// SPDX-License-Identifier: MIT
#include "DX12TextureFormat.h"

DXGI_FORMAT NDX12TextureFormat::GetComputeViewFormat( EComputeTextureFormat Format )
{
	switch ( Format )
	{
	case EComputeTextureFormat::RGBA8: return DXGI_FORMAT_R8G8B8A8_UNORM;
	case EComputeTextureFormat::RGBA16F: return DXGI_FORMAT_R16G16B16A16_FLOAT;
	case EComputeTextureFormat::R32Float: return DXGI_FORMAT_R32_FLOAT;
	case EComputeTextureFormat::R32UInt: return DXGI_FORMAT_R32_UINT;
	case EComputeTextureFormat::R16UInt: return DXGI_FORMAT_R16_UINT;
	case EComputeTextureFormat::R8UNorm: return DXGI_FORMAT_R8_UNORM;
	default: return DXGI_FORMAT_UNKNOWN;
	}
}

bool NDX12TextureFormat::GetComputeCapabilities( ID3D12Device *Device, FComputeTextureCapabilities &Out )
{
	if ( !Device || FAILED( Device->GetDeviceRemovedReason() ) )
	{
		return false;
	}
	D3D12_FEATURE_DATA_FORMAT_SUPPORT Format{ DXGI_FORMAT_R8G8B8A8_UNORM }; // 実際に作成するRGBA8形式の能力。
	D3D12_FEATURE_DATA_FORMAT_SUPPORT Format16F{ DXGI_FORMAT_R16G16B16A16_FLOAT }; // HDR RGBA16F形式の能力。
	D3D12_FEATURE_DATA_FORMAT_SUPPORT R32Float{ DXGI_FORMAT_R32_FLOAT }; // 読み取れる深度のR32Float形式の能力。
	D3D12_FEATURE_DATA_FORMAT_SUPPORT R32UInt{ DXGI_FORMAT_R32_UINT }; // 計算用の32ビット整数画像の能力。
	D3D12_FEATURE_DATA_FORMAT_SUPPORT R16UInt{ DXGI_FORMAT_R16_UINT }; // 三次元のルックアップテーブルに使う16ビット整数画像の能力。
	D3D12_FEATURE_DATA_FORMAT_SUPPORT R8UNorm{ DXGI_FORMAT_R8_UNORM }; // 単一成分の出力に使う8ビット正規化画像の能力。
	D3D12_FEATURE_DATA_D3D12_OPTIONS Options{}; // RGBA8/RGBA16Fのtyped loadを含む追加形式群の能力。
	if ( FAILED( Device->CheckFeatureSupport( D3D12_FEATURE_FORMAT_SUPPORT, &Format, sizeof( Format ) ) ) || FAILED( Device->CheckFeatureSupport( D3D12_FEATURE_FORMAT_SUPPORT, &Format16F, sizeof( Format16F ) ) ) || FAILED( Device->CheckFeatureSupport( D3D12_FEATURE_FORMAT_SUPPORT, &R32Float, sizeof( R32Float ) ) ) || FAILED( Device->CheckFeatureSupport( D3D12_FEATURE_FORMAT_SUPPORT, &R32UInt, sizeof( R32UInt ) ) ) || FAILED( Device->CheckFeatureSupport( D3D12_FEATURE_D3D12_OPTIONS, &Options, sizeof( Options ) ) ) || FAILED( Device->CheckFeatureSupport( D3D12_FEATURE_FORMAT_SUPPORT, &R16UInt, sizeof( R16UInt ) ) ) || FAILED( Device->CheckFeatureSupport( D3D12_FEATURE_FORMAT_SUPPORT, &R8UNorm, sizeof( R8UNorm ) ) ) )
	{
		return false;
	}
	const UINT RequiredRead = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_SHADER_LOAD; // Loadに必要な組合せ。
	const UINT RequiredWrite = D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD | D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE; // 読み書き両方を保証する。
	FComputeTextureCapabilities Result; // 照会が全て成功した場合だけ返す。
	Result.bRGBA8Read = ( Format.Support1 & RequiredRead ) == RequiredRead;
	Result.bRGBA8ReadWrite = Result.bRGBA8Read && Options.TypedUAVLoadAdditionalFormats && ( Format.Support1 & D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW ) && ( Format.Support2 & RequiredWrite ) == RequiredWrite;
	Result.bR32FloatRead = ( R32Float.Support1 & RequiredRead ) == RequiredRead;
	Result.bR32UIntRead = ( R32UInt.Support1 & RequiredRead ) == RequiredRead;
	Result.bR32UIntReadWrite = Result.bR32UIntRead && ( R32UInt.Support1 & D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW ) && ( R32UInt.Support2 & RequiredWrite ) == RequiredWrite;
	Result.bRGBA16FRead = ( Format16F.Support1 & RequiredRead ) == RequiredRead;
	Result.bRGBA16FReadWrite = Result.bRGBA16FRead && Options.TypedUAVLoadAdditionalFormats && ( Format16F.Support1 & D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW ) && ( Format16F.Support2 & RequiredWrite ) == RequiredWrite;
	const UINT RequiredRead3D = D3D12_FORMAT_SUPPORT1_TEXTURE3D | D3D12_FORMAT_SUPPORT1_SHADER_LOAD; // 整数のSampleは形式の旗でなく、拡張画像操作で保証する。
	Result.bR16UIntRead3D = ( R16UInt.Support1 & RequiredRead3D ) == RequiredRead3D;
	const UINT RequiredReadSample = RequiredRead | D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE; // 浮動小数点の単一成分は、pointのSampleとgatherでも読む。
	Result.bR8UNormRead = ( R8UNorm.Support1 & RequiredReadSample ) == RequiredReadSample;
	Result.bR8UNormReadWrite = Result.bR8UNormRead && ( R8UNorm.Support1 & D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW ) && ( R8UNorm.Support2 & RequiredWrite ) == RequiredWrite;
	D3D12_FEATURE_DATA_D3D12_OPTIONS14 Options14 = {}; // 古いOSでは照会が失敗するので、失敗は未対応として扱う。
	Result.bIntegerSampling = SUCCEEDED( Device->CheckFeatureSupport( D3D12_FEATURE_D3D12_OPTIONS14, &Options14, sizeof( Options14 ) ) ) && Options14.AdvancedTextureOpsSupported;
	Out = Result;
	return true;
}

bool NDX12TextureFormat::GetRenderTargetCapabilities( ID3D12Device *Device, FRenderTargetCapabilities &Out )
{
	if ( !Device || FAILED( Device->GetDeviceRemovedReason() ) )
	{
		return false;
	}
	D3D12_FEATURE_DATA_FORMAT_SUPPORT Color{ DXGI_FORMAT_R8G8B8A8_UNORM }; // RGBA8描画先として必要な能力。
	D3D12_FEATURE_DATA_FORMAT_SUPPORT Color16F{ DXGI_FORMAT_R16G16B16A16_FLOAT }; // HDR RGBA16F描画先として必要な能力。
	D3D12_FEATURE_DATA_FORMAT_SUPPORT Depth{ DXGI_FORMAT_D32_FLOAT }; // D32深度書き込みに必要な能力。
	D3D12_FEATURE_DATA_FORMAT_SUPPORT DepthRead{ DXGI_FORMAT_R32_FLOAT }; // D32深度のSRV読み取りに必要な能力。
	if ( FAILED( Device->CheckFeatureSupport( D3D12_FEATURE_FORMAT_SUPPORT, &Color, sizeof( Color ) ) ) || FAILED( Device->CheckFeatureSupport( D3D12_FEATURE_FORMAT_SUPPORT, &Color16F, sizeof( Color16F ) ) ) || FAILED( Device->CheckFeatureSupport( D3D12_FEATURE_FORMAT_SUPPORT, &Depth, sizeof( Depth ) ) ) || FAILED( Device->CheckFeatureSupport( D3D12_FEATURE_FORMAT_SUPPORT, &DepthRead, sizeof( DepthRead ) ) ) )
	{
		return false;
	}
	const UINT RequiredColor = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_RENDER_TARGET | D3D12_FORMAT_SUPPORT1_SHADER_LOAD | D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE | D3D12_FORMAT_SUPPORT1_BLENDABLE; // 描画先と2D/3D/compute入力の共用条件。
	const UINT RequiredColorR32F = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_RENDER_TARGET | D3D12_FORMAT_SUPPORT1_SHADER_LOAD | D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE; // R32_FLOAT単一成分カラー描画先の共用条件（ブレンドは任意）。
	const UINT RequiredDepthWrite = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL; // 深度描画先の条件。
	const UINT RequiredDepthRead = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_SHADER_LOAD; // 深度SRV読み取りの条件。
	FRenderTargetCapabilities Result; // 照会が全て成功した場合だけ返す。
	Result.bRGBA8RenderTarget = ( Color.Support1 & RequiredColor ) == RequiredColor;
	Result.bRGBA16FRenderTarget = ( Color16F.Support1 & RequiredColor ) == RequiredColor;
	Result.bR32FloatRenderTarget = ( DepthRead.Support1 & RequiredColorR32F ) == RequiredColorR32F;
	Result.bR32FloatBlendable = Result.bR32FloatRenderTarget && ( DepthRead.Support1 & D3D12_FORMAT_SUPPORT1_BLENDABLE ) != 0;
	Result.bReadableDepthD32 = ( Depth.Support1 & RequiredDepthWrite ) == RequiredDepthWrite && ( DepthRead.Support1 & RequiredDepthRead ) == RequiredDepthRead;
	Result.MaxColorTargets = Result.bRGBA8RenderTarget ? D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT : 0;
	Out = Result;
	return true;
}
