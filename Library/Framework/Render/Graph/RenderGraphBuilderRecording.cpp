// SPDX-License-Identifier: MIT
#include "RenderGraphBuilder.h"

#include "Library/Core/Interfaces/Asset/TextureBackend.h"
#include "Library/Core/Interfaces/Render/IRenderBufferResources.h"
#include "Library/Core/Thread/GameThread.h"

namespace
{
	// 最後の命令バッファが手放したとき、作成元のゲームスレッドで一度だけ返却する。
	struct FRecordedResource
	{
		TCallable<void()> Release; // 作成元と番号だけを保持し、グラフを参照しない。

		~FRecordedResource()
		{
			if ( IsInGameThread() )
			{
				Release();
			}
			else
			{
				NGameThread::Enqueue( MoveTemp( Release ), "ReleaseRecordedGraphResource" );
			}
		}
	};
}

// 参照を手放す処理は全ての複製で共有し、命令列からは内容を変更させない。
void CRenderGraphBuilder::KeepResource( FDrawResourceOwners& Owners, TCallable<void()> Release )
{
	const auto Resource = MakeShared<FRecordedResource>(); // この番号の最後の所有者だけが解放する。
	Resource->Release = MoveTemp( Release );
	Owners.References.Add( TSharedPtr<const uint8>( Resource, reinterpret_cast<const uint8*>( Resource.Get() ) ) );
}

FImageHandle CRenderGraphBuilder::OwnDrawImage( ITextureBackend& Owner, int32 Number, const FRenderTargetDesc& Desc, bool bCompute )
{
	if ( Number < 0 )
	{
		return {};
	}
	const FImageHandle Image( Number ); // 初回の内容は書き込みパスで決める。
	if ( !ImportImage( Image, false ) )
	{
		Owner.DeleteTexture( Number );
		return {};
	}
	RecordedImages.Add( Number, FRecordedImage{ &Owner, Desc, bCompute } );
	KeepResource( RecordedOwners, [&Owner, Number]() { Owner.DeleteTexture( Number ); } );
	return Image;
}

FImageHandle CRenderGraphBuilder::CreateDrawTarget( ITextureBackend& Owner, const FRenderTargetDesc& Desc )
{
	if ( bExecuting || Path == EPath::Direct || !IsInGameThread() || !Desc.IsValid() )
	{
		return {};
	}
	const auto Reused = ReuseDrawImage( Owner, Desc, false ); // 同じ仕様で返却済みなら新しい番号は不要。
	if ( Reused.IsValid() )
	{
		return Reused;
	}
	if ( Images.Num() >= MaxResources )
	{
		return {};
	}
	return OwnDrawImage( Owner, Owner.CreateRenderTarget( Desc ), Desc, false );
}

FImageHandle CRenderGraphBuilder::CreateDrawComputeImage( ITextureBackend& Owner, int32 Width, int32 Height )
{
	if ( bExecuting || Path == EPath::Direct || !IsInGameThread() || Width <= 0 || Height <= 0 || Width > FRenderTargetDesc::MaxSize || Height > FRenderTargetDesc::MaxSize )
	{
		return {};
	}
	const FRenderTargetDesc Desc{ Width, Height, true, false }; // 計算画像は常に RGBA8 で深度を持たない。
	const auto Reused = ReuseDrawImage( Owner, Desc, true ); // 同じ仕様で返却済みなら新しい番号は不要。
	if ( Reused.IsValid() )
	{
		return Reused;
	}
	if ( Images.Num() >= MaxResources )
	{
		return {};
	}
	return OwnDrawImage( Owner, Owner.CreateComputeTexture( Width, Height ), Desc, true );
}

FBufferResourceHandle CRenderGraphBuilder::CreateDrawBuffer( IRenderBufferResources& Owner, TArrayView<const uint8> Bytes, ERenderBufferShaderAccess Access )
{
	if ( bExecuting || Path == EPath::Direct || !IsInGameThread() || Buffers.Num() + GetTransientRequestCount() >= MaxResources || !Bytes.GetData() || Bytes.Num() <= 0 || Bytes.Num() % 4 != 0 )
	{
		return {};
	}
	if ( Access != ERenderBufferShaderAccess::Read && Access != ERenderBufferShaderAccess::ReadWrite )
	{
		return {};
	}
	const auto Number = Owner.CreateBuffer( Bytes, Access ); // 初期値は作成時に複写する。
	if ( !Number.IsValid() )
	{
		return {};
	}
	if ( !ImportBuffer( Number, true ) )
	{
		Owner.ReleaseBuffer( Number );
		return {};
	}
	Path = EPath::Draw;
	RecordedBuffers.Add( Number.Value, Access );
	KeepResource( RecordedOwners, [&Owner, Number]() { Owner.ReleaseBuffer( Number ); } );
	return Number;
}

bool CRenderGraphBuilder::CheckRecordedAccess( const FRenderGraphComputePassDesc& Pass ) const
{
	for ( const auto& Slot : Pass.Buffers )
	{
		const auto* Access = RecordedBuffers.Find( Slot.Resource.Value ); // 外部のバッファは提出先が確認する。
		if ( Access && Slot.Access != FRenderGraphComputePassDesc::EAccess::Read && *Access != ERenderBufferShaderAccess::ReadWrite )
		{
			return false;
		}
	}
	for ( const auto& Slot : Pass.Textures )
	{
		const auto* Image = ComputeImages.Find( Slot.Resource.Value ); // GPU の番号から記録用の番号へ戻す。
		const auto* Compute = Image ? RecordedImages.Find( *Image ) : nullptr; // 描画先は計算で上書きできない。
		if ( Compute && !Compute->bCompute && Slot.Access != FRenderGraphComputePassDesc::EAccess::Read )
		{
			return false;
		}
	}
	return true;
}
