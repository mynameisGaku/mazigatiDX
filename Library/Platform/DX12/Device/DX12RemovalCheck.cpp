// SPDX-License-Identifier: MIT
#include "DX12RemovalCheck.h"

namespace
{
	constexpr int32 StateUnknown = 0; // まだ確認していない。
	constexpr int32 StateLive = 1; // 確認したら、喪失していなかった。
	constexpr int32 StateRemoved = 2; // 確認したら、喪失していた（喪失は戻らないので、区間の間は変わらない）。

	thread_local ID3D12Device* ScopeDevice = nullptr; // 確認をまとめている GPU。区間の外では nullptr。
	thread_local int32 ScopeState = StateUnknown; // その GPU の、区間の中での確認結果。
}

bool NDX12DeviceRemoval::IsRemoved( ID3D12Device* Device )
{
	if ( !Device )
	{
		return true;
	}
	if ( Device != ScopeDevice )
	{
		return FAILED( Device->GetDeviceRemovedReason() );
	}
	if ( ScopeState == StateUnknown )
	{
		ScopeState = FAILED( Device->GetDeviceRemovedReason() ) ? StateRemoved : StateLive;
	}
	return ScopeState == StateRemoved;
}

FDX12RemovalCheckScope::FDX12RemovalCheckScope( ID3D12Device* InDevice )
{
	if ( !InDevice || InDevice == ScopeDevice )
	{
		bNested = true; // 外側の区間の結果を、そのまま使う。
		return;
	}
	PreviousDevice = ScopeDevice;
	PreviousState = ScopeState;
	ScopeDevice = InDevice;
	ScopeState = StateUnknown;
}

FDX12RemovalCheckScope::~FDX12RemovalCheckScope()
{
	if ( bNested )
	{
		return;
	}
	ScopeDevice = PreviousDevice;
	ScopeState = PreviousState;
}
