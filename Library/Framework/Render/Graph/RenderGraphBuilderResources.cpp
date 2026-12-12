// SPDX-License-Identifier: MIT
#include "RenderGraphBuilder.h"

#include "Library/Core/Interfaces/Render/IRenderBufferResources.h"
#include "Library/Core/Interfaces/Render/IRenderTextureResources.h"
#include "Library/Framework/Render/Types/RenderTargetTypes.h"

CRenderGraphBuilder::~CRenderGraphBuilder()
{
	Reset();
}

bool CRenderGraphBuilder::Reset()
{
	if ( bExecuting ) { return false; }
	bExecuting = true;
	// コールバックが参照していた資源はコールバックよりも長く保持する。
	Passes.Reset();
	RecordedOwners.References.Reset();
	RecordedImages.Reset();
	RecordedBuffers.Reset();
	for ( const auto& Pair : OwnedTextures ) { Pair.Value.Owner->ReleaseTexture( FTextureResourceHandle( Pair.Key ) ); }
	for ( const auto& Pair : OwnedBuffers ) { Pair.Value.Owner->ReleaseBuffer( FBufferResourceHandle( Pair.Key ) ); }
	OwnedTextures.Reset();
	OwnedBuffers.Reset();
	Textures.Reset();
	Buffers.Reset();
	Images.Reset();
	ComputeImages.Reset();
	Path = EPath::Undecided;
	bReplaced = false;
	bExecuting = false;
	return true;
}

bool CRenderGraphBuilder::CanCreateTexture( int32 Width, int32 Height ) const
{
	return !bExecuting && Path != EPath::Draw && Textures.Num() < MaxResources && Width > 0 && Height > 0 && Width <= FRenderTargetDesc::MaxSize && Height <= FRenderTargetDesc::MaxSize;
}

FTextureResourceHandle CRenderGraphBuilder::OwnTexture( FTextureResourceHandle Texture, const FOwnedTexture& Info, bool bHasContents )
{
	if ( !Texture.IsValid() ) { return {}; }
	if ( !ImportTexture( Texture, bHasContents ) )
	{
		Info.Owner->ReleaseTexture( Texture );
		return {};
	}
	OwnedTextures.Add( Texture.Value, Info );
	return Texture;
}

FTextureResourceHandle CRenderGraphBuilder::CreateRenderTarget( IRenderTextureResources& Owner, int32 Width, int32 Height, ERenderTargetColorFormat Format )
{
	if ( !CanCreateTexture( Width, Height ) ) { return {}; }
	// 作成時の消去色に依存させず、グラフを再実行するときも最初の書き込みを必須にする。
	switch ( Format )
	{
	case ERenderTargetColorFormat::RGBA8:
		return OwnTexture( Owner.CreateRenderTargetRGBA8( Width, Height ), { &Owner, ETextureUse::Color, EComputeTextureFormat::RGBA8, Width, Height }, false );
	case ERenderTargetColorFormat::RGBA16F:
		return OwnTexture( Owner.CreateRenderTargetRGBA16F( Width, Height ), { &Owner, ETextureUse::Color, EComputeTextureFormat::RGBA16F, Width, Height }, false );
	case ERenderTargetColorFormat::R32Float:
		return OwnTexture( Owner.CreateRenderTargetR32Float( Width, Height ), { &Owner, ETextureUse::Color, EComputeTextureFormat::R32Float, Width, Height }, false );
	default:
		return {};
	}
}

FTextureResourceHandle CRenderGraphBuilder::CreateDepthTexture( IRenderTextureResources& Owner, int32 Width, int32 Height )
{
	if ( !CanCreateTexture( Width, Height ) ) { return {}; }
	return OwnTexture( Owner.CreateDepthTextureD32( Width, Height ), { &Owner, ETextureUse::Depth, EComputeTextureFormat::R32Float, Width, Height }, false );
}

FTextureResourceHandle CRenderGraphBuilder::CreateComputeTexture( IRenderTextureResources& Owner, int32 Width, int32 Height, EComputeTextureFormat Format )
{
	if ( !CanCreateTexture( Width, Height ) ) { return {}; }
	const FOwnedTexture Info{ &Owner, ETextureUse::Compute, Format, Width, Height }; // この二形式は初期転送が不要。
	if ( Format == EComputeTextureFormat::R8UNorm ) { return OwnTexture( Owner.CreateComputeTextureR8UNorm( Width, Height ), Info, false ); }
	if ( Format == EComputeTextureFormat::R32UInt ) { return OwnTexture( Owner.CreateComputeTextureR32UInt( Width, Height, 1 ), Info, false ); }
	return {};
}

FTextureResourceHandle CRenderGraphBuilder::CreateComputeTexture( IRenderTextureResources& Owner, int32 Width, int32 Height, TArrayView<const FColor32> Pixels )
{
	if ( !CanCreateTexture( Width, Height ) || !Pixels.GetData() || Pixels.Num() != Width * Height ) { return {}; }
	return OwnTexture( Owner.CreateComputeTextureRGBA8( Width, Height, Pixels.GetData() ), { &Owner, ETextureUse::Compute, EComputeTextureFormat::RGBA8, Width, Height }, true );
}

FTextureResourceHandle CRenderGraphBuilder::CreateComputeTexture( IRenderTextureResources& Owner, int32 Width, int32 Height, TArrayView<const FColor> Pixels )
{
	if ( !CanCreateTexture( Width, Height ) || !Pixels.GetData() || Pixels.Num() != Width * Height ) { return {}; }
	return OwnTexture( Owner.CreateComputeTextureRGBA16F( Width, Height, Pixels.GetData() ), { &Owner, ETextureUse::Compute, EComputeTextureFormat::RGBA16F, Width, Height }, true );
}

FBufferResourceHandle CRenderGraphBuilder::CreateBuffer( IRenderBufferResources& Owner, TArrayView<const uint8> Bytes, ERenderBufferShaderAccess Access )
{
	if ( bExecuting || Path == EPath::Draw || Buffers.Num() >= MaxResources || !Bytes.GetData() || Bytes.Num() <= 0 || Bytes.Num() % 4 != 0 ) { return {}; }
	if ( Access != ERenderBufferShaderAccess::Read && Access != ERenderBufferShaderAccess::ReadWrite ) { return {}; }
	const FBufferResourceHandle Buffer = Owner.CreateBuffer( Bytes, Access ); // 初期データは所有元で複写する。
	if ( !Buffer.IsValid() ) { return {}; }
	if ( !ImportBuffer( Buffer, true ) )
	{
		Owner.ReleaseBuffer( Buffer );
		return {};
	}
	// 命令列への記録だけでは番号の利用が終わらない。所有する場合は直接実行に限定する。
	Path = EPath::Direct;
	OwnedBuffers.Add( Buffer.Value, FOwnedBuffer{ &Owner, Access } );
	return Buffer;
}

bool CRenderGraphBuilder::CheckOwnedResources( const FPass& Pass ) const
{
	if ( Pass.Compute )
	{
		for ( const auto& Slot : Pass.Compute->Buffers )
		{
			const FOwnedBuffer* Info = OwnedBuffers.Find( Slot.Resource.Value ); // 読み取り専用バッファを上書きさせない。
			if ( Info && Slot.Access != FRenderGraphComputePassDesc::EAccess::Read && Info->Access != ERenderBufferShaderAccess::ReadWrite ) { return false; }
		}
		for ( const auto& Slot : Pass.Compute->Textures )
		{
			const FOwnedTexture* Info = OwnedTextures.Find( Slot.Resource.Value ); // 色と深度は計算の入力だけに使える。
			if ( Info && Slot.Access != FRenderGraphComputePassDesc::EAccess::Read && Info->Use != ETextureUse::Compute ) { return false; }
		}
		return true;
	}
	if ( Pass.CopySource.IsValid() )
	{
		const FOwnedTexture* Source = OwnedTextures.Find( Pass.CopySource.Value ); // 画像全体のコピーに対応する三形式を照合する。
		const FOwnedTexture* Target = OwnedTextures.Find( Pass.CopyDestination.Value ); // 片方が外部画像なら寸法と形式は提出先が調べる。
		const auto CanCopy = []( const FOwnedTexture* Image )
		{
			return !Image || ( Image->Use != ETextureUse::Depth && ( Image->Format == EComputeTextureFormat::RGBA8 || Image->Format == EComputeTextureFormat::RGBA16F || Image->Format == EComputeTextureFormat::R32Float ) );
		};
		return CanCopy( Source ) && CanCopy( Target ) && ( !Source || !Target || ( Source->Width == Target->Width && Source->Height == Target->Height && Source->Format == Target->Format ) );
	}
	const FOwnedTexture* Size = nullptr; // 最初に見つかった一時描画先の寸法に合わせる。
	const auto Matches = [&]( FTextureResourceHandle Texture, ETextureUse Use )
	{
		const FOwnedTexture* Info = OwnedTextures.Find( Texture.Value ); // 外部の描画先はここでは判定できない。
		if ( !Info ) { return true; }
		if ( !Size ) { Size = Info; }
		return Info->Use == Use && Size->Width == Info->Width && Size->Height == Info->Height;
	};
	for ( const auto& Color : Pass.Desc.Colors )
	{
		if ( !Matches( Color.Target, ETextureUse::Color ) ) { return false; }
	}
	return !Pass.Desc.Depth.IsValid() || Matches( Pass.Desc.Depth, ETextureUse::Depth );
}
