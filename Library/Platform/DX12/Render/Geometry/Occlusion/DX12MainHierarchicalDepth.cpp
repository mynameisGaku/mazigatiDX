// SPDX-License-Identifier: MIT
#include "DX12MainHierarchicalDepth.h"
#include "Library/Core/Log/Log.h"
#include "Library/Platform/DX12/DX12Log.h"
#include "Library/Platform/System/CommandLine.h"

void CDX12MainHierarchicalDepth::BeginFrame( ID3D12Device *InDevice, ID3D12Resource *InDepth )
{
	State = EState::AwaitingClear;
	if ( !InDevice || !InDepth )
	{
		EndFrame();
		return;
	}
	const D3D12_RESOURCE_DESC Desc = InDepth->GetDesc(); // 生成できなかった場合の通常の型付き深度も受け付ける。
	Device = InDevice;
	Depth = Desc.Format == DXGI_FORMAT_R32_TYPELESS ? InDepth : nullptr;
	Width = static_cast<uint32>( Desc.Width );
	Height = Desc.Height;
}

void CDX12MainHierarchicalDepth::EndFrame()
{
	Device = nullptr;
	Depth = nullptr;
}

void CDX12MainHierarchicalDepth::ReleaseSizedResourcesAfterGPUIdle()
{
	Snapshot = {};
}

void CDX12MainHierarchicalDepth::NotifyClear()
{
	State = State == EState::Available || State == EState::Finished ? EState::Finished : EState::AwaitingDepthWrite;
}

void CDX12MainHierarchicalDepth::NotifyDepthWrite( bool bMayIncreaseDepth )
{
	if ( State == EState::AwaitingDepthWrite )
	{
		State = EState::ReadyToBuild;
	}
	else if ( State == EState::Available && bMayIncreaseDepth )
	{
		State = EState::Finished;
	}
}

void CDX12MainHierarchicalDepth::OnMainCommandListSubmitted()
{
	if ( State == EState::Available )
	{
		State = EState::Finished;
	}
	else if ( State == EState::ReadyToBuild )
	{
		State = EState::AwaitingDepthWrite;
	}
}

const FDX12HierarchicalDepthSnapshot *CDX12MainHierarchicalDepth::PrepareForDraw( ID3D12GraphicsCommandList *Commands, const D3D12_VIEWPORT &Viewport )
{
	if ( ( State != EState::ReadyToBuild && State != EState::Available ) || !Commands || !Depth || !FDX12HierarchicalDepthSnapshot::MatchesViewport( Viewport, Width, Height ) )
	{
		return nullptr;
	}
	if ( State == EState::Available )
	{
		return &Snapshot;
	}
	// 同じ命令列の直前まで DSV として使っていた深度を一度だけ読み取る。後続の描画が PSO・ヒープ・描画先を束縛し直す。
	Commands->OMSetRenderTargets( 0, nullptr, FALSE, nullptr );
	D3D12_RESOURCE_BARRIER Barrier = {}; // 元の深度を書き込み状態から計算シェーダーの読み取り状態へ移す。
	Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	Barrier.Transition = { Depth, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE };
	Commands->ResourceBarrier( 1, &Barrier );
	const bool bBuilt = Builder.Record( Device, Commands, Depth, MaxBufferBytes, Snapshot ); // 割当失敗や予算超過なら通常の深度テストで描く。
	Barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	Barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
	Commands->ResourceBarrier( 1, &Barrier );
	State = bBuilt ? EState::Available : EState::Finished;
	static const bool bReport = NCommandLine::HasFlag( "meshlet-indirect-stats" ); // 診断時に実際の階層生成回数を数えられるようにする。
	if ( bBuilt && bReport )
	{
		LOG( LogDX12, Display, "DX12 main hierarchical depth built" );
	}
	return bBuilt ? &Snapshot : nullptr;
}
