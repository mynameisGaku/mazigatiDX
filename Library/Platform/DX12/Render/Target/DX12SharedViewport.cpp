// SPDX-License-Identifier: MIT
#include "DX12SharedViewport.h"
#include "Library/Platform/DX12/Device/DX12Device.h"

namespace
{
	// 主画面と同じ、縮小段や配列のない単一の RGBA8 画像だけを読み取る。
	bool IsScreenImage( const D3D12_RESOURCE_DESC& Desc, int32 Width, int32 Height )
	{
		return Desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && Desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM && Desc.Width == static_cast<UINT64>( Width ) && Desc.Height == static_cast<UINT>( Height ) && Desc.DepthOrArraySize == 1 && Desc.MipLevels == 1 && Desc.SampleDesc.Count == 1 && !( Desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE );
	}

	// 画像全体の用途を切り替える。共有画像は両プロセスが COMMON の状態で受け渡す。
	D3D12_RESOURCE_BARRIER Transition( ID3D12Resource* Image, D3D12_RESOURCE_STATES Before, D3D12_RESOURCE_STATES After )
	{
		D3D12_RESOURCE_BARRIER Barrier = {}; // 色画像は一面だけで、全体を同時に使用する。
		Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		Barrier.Transition.pResource = Image;
		Barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		Barrier.Transition.StateBefore = Before;
		Barrier.Transition.StateAfter = After;
		return Barrier;
	}
}

CDX12SharedViewport::~CDX12SharedViewport()
{
	for ( int32 Index = 0; Index < IViewportExchange::SlotCount; ++Index )
	{
		if ( Handles[Index] )
		{
			CloseHandle( Handles[Index] );
		}
		if ( Pool && Views[Index].Owner )
		{
			Pool->Release( Views[Index] );
		}
	}
}

bool CDX12SharedViewport::StartSending( CDX12Device& Device, IViewportExchange& Exchange )
{
	auto* GPU = Device.GetNativeDevice(); // 主画面と同じ GPU に転送先を用意する。
	if ( !GPU || Sender || Pool || bDetached )
	{
		return false;
	}
	Width = Device.GetWidth();
	Height = Device.GetHeight();
	D3D12_HEAP_PROPERTIES Heap = {}; // CPU への読み戻しを伴わない共有用の領域。
	Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	Heap.CreationNodeMask = 1;
	Heap.VisibleNodeMask = 1;
	D3D12_RESOURCE_DESC Desc = {}; // 主画面を変換せずに一度のコピーで転送する。
	Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	Desc.Width = Width;
	Desc.Height = Height;
	Desc.DepthOrArraySize = 1;
	Desc.MipLevels = 1;
	Desc.SampleDesc.Count = 1;
	Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	uint64 Values[IViewportExchange::SlotCount] = {}; // すべて作成できてから相手へ渡す番号。
	for ( int32 Index = 0; Index < IViewportExchange::SlotCount; ++Index )
	{
		if ( FAILED( GPU->CreateCommittedResource( &Heap, D3D12_HEAP_FLAG_SHARED, &Desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS( &Images[Index] ) ) ) || FAILED( GPU->CreateSharedHandle( Images[Index].Get(), nullptr, GENERIC_ALL, nullptr, &Handles[Index] ) ) )
		{
			return false;
		}
		Values[Index] = reinterpret_cast<uintptr>( Handles[Index] );
	}
	if ( !Exchange.PublishImages( Values, Width, Height ) )
	{
		return false;
	}
	Sender = &Exchange;
	return true;
}

bool CDX12SharedViewport::OpenImages( CDX12Device& Device, IViewportExchange& Exchange )
{
	uint64 Values[IViewportExchange::SlotCount] = {}; // このプロセス用に複製したハンドル。一つでも開けない場合も全数閉じる。
	if ( Sender || Pool || bDetached || !Exchange.OpenImages( Values, Width, Height ) )
	{
		return false;
	}
	auto* GPU = Device.GetNativeDevice(); // 他の GPU からの画像は共有用ハンドルを開けない。
	Pool = Device.GetDescriptorPool();
	bool bValid = GPU && Pool && Width > 0 && Height > 0 && Width <= D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION && Height <= D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION; // 寸法と各画像の照合結果。
	D3D12_SHADER_RESOURCE_VIEW_DESC View = {}; // 主画面のアルファは表示時と同じく無視し、常に不透明として合成する。
	View.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	View.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	View.Texture2D.MipLevels = 1;
	View.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING( 0, 1, 2, D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1 );
	for ( int32 Index = 0; Index < IViewportExchange::SlotCount; ++Index )
	{
		const HANDLE Handle = reinterpret_cast<HANDLE>( static_cast<uintptr>( Values[Index] ) ); // 開いた画像自体はハンドルを閉じてからも使える。
		bValid = bValid && Handle && SUCCEEDED( GPU->OpenSharedHandle( Handle, IID_PPV_ARGS( &Images[Index] ) ) ) && IsScreenImage( Images[Index]->GetDesc(), Width, Height ) && Pool->Allocate( Views[Index] );
		if ( Handle )
		{
			CloseHandle( Handle );
		}
		if ( bValid )
		{
			GPU->CreateShaderResourceView( Images[Index].Get(), &View, Views[Index].Cpu );
		}
	}
	if ( !bValid )
	{
		Exchange.ReportImageError();
	}
	return bValid;
}

void CDX12SharedViewport::BeginFrameAfterGPUIdle()
{
	if ( Sender && Slot >= 0 )
	{
		// 前の提出の GPU 完了を確認してから、読み手へこの番号を渡す。
		Sender->FinishWrite( Slot );
		Slot = -1;
	}
	bAcquired = false;
}

void CDX12SharedViewport::RecordFrame( CDX12Device& Device )
{
	if ( !Sender || Slot >= 0 )
	{
		return;
	}
	auto* Source = Device.GetFrameColorResource(); // 主画面の UI まで含めた色。
	auto* Commands = Device.GetFrameCommands(); // 提出前の主画面の命令列。
	if ( !Source || !Commands || Device.GetWidth() != Width || Device.GetHeight() != Height )
	{
		Sender->ReportImageError();
		Detach();
		return;
	}
	Slot = Sender->BeginWrite();
	if ( Slot < 0 )
	{
		return;
	}
	if ( Slot >= IViewportExchange::SlotCount )
	{
		Sender->ReportImageError();
		Detach();
		return;
	}
	auto* Dest = Images[Slot].Get(); // 表示中や未完了の画像には書き込まない。
	const D3D12_RESOURCE_BARRIER Enter[] = { Transition( Source, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE ), Transition( Dest, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST ) }; // コピーする二枚だけ用途を変える。
	Commands->ResourceBarrier( 2, Enter );
	Commands->CopyResource( Dest, Source );
	const D3D12_RESOURCE_BARRIER Leave[] = { Transition( Source, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET ), Transition( Dest, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON ) }; // 主画面を元へ戻し、共有画像を引き渡せる状態にする。
	Commands->ResourceBarrier( 2, Leave );
}

uint64 CDX12SharedViewport::ReceiveImage( IViewportExchange& Exchange, int32& OutWidth, int32& OutHeight )
{
	if ( !Pool || bDetached )
	{
		return 0;
	}
	if ( !bAcquired )
	{
		Slot = Exchange.AcquireLatest( Slot );
		bAcquired = true;
	}
	if ( Slot < 0 )
	{
		return 0;
	}
	if ( Slot >= IViewportExchange::SlotCount )
	{
		Exchange.ReportImageError();
		Detach();
		return 0;
	}
	OutWidth = Width;
	OutHeight = Height;
	// 読み取りだけなので COMMON からの暗黙の遷移を使う。GPU が描画を終えると自動で COMMON に戻る。
	return Views[Slot].Gpu.ptr;
}

void CDX12SharedViewport::Detach()
{
	Sender = nullptr;
	bDetached = true;
}
