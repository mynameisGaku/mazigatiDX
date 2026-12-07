// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Platform/System/WindowsInclude.h"
#include "Library/Core/Types/TypeDefinition.h"
#include <d3d12.h>

// デバイス喪失の確認（GetDeviceRemovedReason）は、カーネルへ入るので、1 回で約 180 ns かかる。
// 1 回の描画の中で、PSO の取得・転送領域の確保・画像や頂点バッファの取得が、それぞれ確認すると、
// 描画 1 回に使う時間の半分近くが、確認だけになる（5000 回の描画で、9.2 ms のうち 4.4 ms）。
// FDX12RemovalCheckScope の中では、最初の確認の結果を覚え、同じデバイスへの確認には、その結果を返す。
// 外では、これまで通り、毎回デバイスへ尋ねる（描画の外から直接呼ばれたときは、その時点の状態を見る）。
namespace NDX12DeviceRemoval
{
	// デバイスが喪失していたら true。nullptr は喪失として扱う。
	bool IsRemoved( ID3D12Device* Device );
}

// 描画 1 回のような短い区間の間、デバイス喪失の確認を、最初の 1 回にまとめる。
// 効くのは同じスレッドの中だけ。同じデバイスで入れ子にしたときは、外側の結果を使う。
class FDX12RemovalCheckScope
{
public:
	// 区間の間、この GPU への確認を、1 回にまとめる。
	explicit FDX12RemovalCheckScope( ID3D12Device* InDevice );
	// 区間の前の状態へ戻す。
	~FDX12RemovalCheckScope();
	FDX12RemovalCheckScope( const FDX12RemovalCheckScope& ) = delete;
	FDX12RemovalCheckScope& operator=( const FDX12RemovalCheckScope& ) = delete;
private:
	ID3D12Device* PreviousDevice = nullptr; // 区間に入る前に、確認をまとめていた GPU。
	int32 PreviousState = 0; // 区間に入る前の確認の結果。
	bool bNested = false; // 同じ GPU の外側の区間があるので、何も変えていない。
};
