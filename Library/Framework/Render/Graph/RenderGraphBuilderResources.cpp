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
	if ( bExecuting )
	{
		return false;
	}
	bExecuting = true;
	// コールバックが参照していた資源はコールバックよりも長く保持する。
	Passes.Reset();
	ImageLifetimes.Reset();
	BufferLifetimes.Reset();
	ScratchBuffers.Reset();
	Transients.Reset();
	ReuseCount = 0;
	RecordedOwners.References.Reset();
	RecordedImages.Reset();
	RecordedBuffers.Reset();
	for ( const auto& Pair : OwnedTextures )
	{
		Pair.Value.Owner->ReleaseTexture( FTextureResourceHandle( Pair.Key ) );
	}
	for ( const auto& Pair : OwnedBuffers )
	{
		Pair.Value.Owner->ReleaseBuffer( FBufferResourceHandle( Pair.Key ) );
	}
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
	return !bExecuting && Path != EPath::Draw && Width > 0 && Height > 0 && Width <= FRenderTargetDesc::MaxSize && Height <= FRenderTargetDesc::MaxSize;
}

FTextureResourceHandle CRenderGraphBuilder::OwnTexture( FTextureResourceHandle Texture, const FOwnedTexture& Info, bool bHasContents )
{
	if ( !Texture.IsValid() )
	{
		return {};
	}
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
	if ( !CanCreateTexture( Width, Height ) )
	{
		return {};
	}
	FOwnedTexture Info{ &Owner, ETextureUse::Color, EComputeTextureFormat::RGBA8, Width, Height }; // GPU 側の形式で照合する。
	if ( Format == ERenderTargetColorFormat::RGBA16F )
	{
		Info.Format = EComputeTextureFormat::RGBA16F;
	}
	else if ( Format == ERenderTargetColorFormat::R32Float )
	{
		Info.Format = EComputeTextureFormat::R32Float;
	}
	else if ( Format != ERenderTargetColorFormat::RGBA8 )
	{
		return {};
	}
	const auto Reused = ReuseTexture( Info ); // 再利用では物理資源の数が増えない。
	if ( Reused.IsValid() || Textures.Num() >= MaxResources )
	{
		return Reused;
	}
	if ( Format == ERenderTargetColorFormat::RGBA16F )
	{
		return OwnTexture( Owner.CreateRenderTargetRGBA16F( Width, Height ), Info, false );
	}
	if ( Format == ERenderTargetColorFormat::R32Float )
	{
		return OwnTexture( Owner.CreateRenderTargetR32Float( Width, Height ), Info, false );
	}
	return OwnTexture( Owner.CreateRenderTargetRGBA8( Width, Height ), Info, false );
}

FTextureResourceHandle CRenderGraphBuilder::CreateDepthTexture( IRenderTextureResources& Owner, int32 Width, int32 Height )
{
	if ( !CanCreateTexture( Width, Height ) )
	{
		return {};
	}
	const FOwnedTexture Info{ &Owner, ETextureUse::Depth, EComputeTextureFormat::R32Float, Width, Height }; // 形式や用途の異なる領域は使い回さない。
	const auto Reused = ReuseTexture( Info ); // 登録上限に達しても再利用は可能。
	if ( Reused.IsValid() || Textures.Num() >= MaxResources )
	{
		return Reused;
	}
	return OwnTexture( Owner.CreateDepthTextureD32( Width, Height ), Info, false );
}

FTextureResourceHandle CRenderGraphBuilder::CreateComputeTexture( IRenderTextureResources& Owner, int32 Width, int32 Height, EComputeTextureFormat Format )
{
	if ( !CanCreateTexture( Width, Height ) )
	{
		return {};
	}
	const FOwnedTexture Info{ &Owner, ETextureUse::Compute, Format, Width, Height }; // この二形式は初期転送が不要。
	if ( Format != EComputeTextureFormat::R8UNorm && Format != EComputeTextureFormat::R32UInt )
	{
		return {};
	}
	const auto Reused = ReuseTexture( Info ); // 初期転送を要求しない場合だけ再利用する。
	if ( Reused.IsValid() || Textures.Num() >= MaxResources )
	{
		return Reused;
	}
	if ( Format == EComputeTextureFormat::R8UNorm )
	{
		return OwnTexture( Owner.CreateComputeTextureR8UNorm( Width, Height ), Info, false );
	}
	if ( Format == EComputeTextureFormat::R32UInt )
	{
		return OwnTexture( Owner.CreateComputeTextureR32UInt( Width, Height, 1 ), Info, false );
	}
	return {};
}

FTextureResourceHandle CRenderGraphBuilder::CreateComputeTexture( IRenderTextureResources& Owner, int32 Width, int32 Height, TArrayView<const FColor32> Pixels )
{
	if ( !CanCreateTexture( Width, Height ) || Textures.Num() >= MaxResources || !Pixels.GetData() || Pixels.Num() != Width * Height )
	{
		return {};
	}
	return OwnTexture( Owner.CreateComputeTextureRGBA8( Width, Height, Pixels.GetData() ), { &Owner, ETextureUse::Compute, EComputeTextureFormat::RGBA8, Width, Height }, true );
}

FTextureResourceHandle CRenderGraphBuilder::CreateComputeTexture( IRenderTextureResources& Owner, int32 Width, int32 Height, TArrayView<const FColor> Pixels )
{
	if ( !CanCreateTexture( Width, Height ) || Textures.Num() >= MaxResources || !Pixels.GetData() || Pixels.Num() != Width * Height )
	{
		return {};
	}
	return OwnTexture( Owner.CreateComputeTextureRGBA16F( Width, Height, Pixels.GetData() ), { &Owner, ETextureUse::Compute, EComputeTextureFormat::RGBA16F, Width, Height }, true );
}

FBufferResourceHandle CRenderGraphBuilder::CreateBuffer( IRenderBufferResources& Owner, TArrayView<const uint8> Bytes, ERenderBufferShaderAccess Access )
{
	if ( bExecuting || Path == EPath::Draw || Buffers.Num() + GetTransientRequestCount() >= MaxResources || !Bytes.GetData() || Bytes.Num() <= 0 || Bytes.Num() % 4 != 0 )
	{
		return {};
	}
	if ( Access != ERenderBufferShaderAccess::Read && Access != ERenderBufferShaderAccess::ReadWrite )
	{
		return {};
	}
	const FBufferResourceHandle Buffer = Owner.CreateBuffer( Bytes, Access ); // 初期データは所有元で複写する。
	if ( !Buffer.IsValid() )
	{
		return {};
	}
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
			if ( Info && Slot.Access != FRenderGraphComputePassDesc::EAccess::Read && Info->Access != ERenderBufferShaderAccess::ReadWrite )
			{
				return false;
			}
		}
		for ( const auto& Slot : Pass.Compute->Textures )
		{
			const FOwnedTexture* Info = OwnedTextures.Find( Slot.Resource.Value ); // 色と深度は計算の入力だけに使える。
			if ( Info && Slot.Access != FRenderGraphComputePassDesc::EAccess::Read && Info->Use != ETextureUse::Compute )
			{
				return false;
			}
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
		if ( !Info )
		{
			return true;
		}
		if ( !Size )
		{
			Size = Info;
		}
		return Info->Use == Use && Size->Width == Info->Width && Size->Height == Info->Height;
	};
	for ( const auto& Color : Pass.Desc.Colors )
	{
		if ( !Matches( Color.Target, ETextureUse::Color ) )
		{
			return false;
		}
	}
	return !Pass.Desc.Depth.IsValid() || Matches( Pass.Desc.Depth, ETextureUse::Depth );
}
