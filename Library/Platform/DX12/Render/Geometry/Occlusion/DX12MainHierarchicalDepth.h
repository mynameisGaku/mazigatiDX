// SPDX-License-Identifier: MIT
#pragma once
#include "DX12HierarchicalDepth.h"

// 主画面の深度を同じフレームの描画から一度だけ縮小し、まだ使える階層を描画器へ貸す。
class CDX12MainHierarchicalDepth
{
  public:
	// 前フレームの GPU 完了後に、主画面の深度を借りる。読み取れない形式の場合は通常描画を続ける。
	void BeginFrame( ID3D12Device *InDevice, ID3D12Resource *InDepth );
	// 借りた記録先を外す。提出済みの階層とその記述子は GPU の完了まで保持する。
	void EndFrame();
	// リサイズで GPU が停止した後、旧寸法の階層と元画像への参照を解放する。
	void ReleaseSizedResourcesAfterGPUIdle();
	// このフレームの主画面にシェーダーから読める深度があるか。
	bool IsEnabled() const { return Depth != nullptr; }
	// 全画素の消去を記録した。以前の壁はこの時点で効力を失う。
	void NotifyClear();
	// 深度に書ける描画を記録した。より遠くへ書ける場合は生成済みの階層を無効にする。
	void NotifyDepthWrite( bool bMayIncreaseDepth );
	// 主画面を途中提出した。次の命令列に生成済みの階層や遮蔽物の記録を引き継がない。
	void OnMainCommandListSubmitted();
	// 遮蔽物を描いた後の最初の有効候補で階層を作る。範囲が合わない場合や準備失敗時は nullptr。
	const FDX12HierarchicalDepthSnapshot *PrepareForDraw( ID3D12GraphicsCommandList *Commands, const D3D12_VIEWPORT &Viewport );

  private:
	// 生成を一度だけ記録し、GPU 使用中の同じバッファへの上書きを防ぐための段階。
	enum class EState : uint8
	{
		AwaitingClear, // このフレームでまだ全画素を初期化していない。
		AwaitingDepthWrite, // 深度を初期化したが、この命令列で遮蔽物を描いていない。
		ReadyToBuild, // 深度を書ける描画があり、次の候補で初めて階層を生成できる。
		Available, // 生成済みで、その後の描画でも遮蔽が保たれている。
		Finished // 生成に失敗したか、生成後に深度の消去・遠方への書き込み・途中提出があった。
	};
	CDX12HierarchicalDepth Builder; // GPU の深度縮小パイプライン。
	FDX12HierarchicalDepthSnapshot Snapshot; // 主画面専用の一組。次フレームの GPU 完了後まで上書きしない。
	ID3D12Device *Device = nullptr; // 今回のフレームでだけ借りる生成先の GPU。
	ID3D12Resource *Depth = nullptr; // 主画面の描画器が所有する、読み取り可能な D32 の実体。
	uint32 Width = 0, Height = 0; // 元の深度と viewport の寸法を照合する。
	EState State = EState::AwaitingClear; // このフレームでの生成と使用の段階。
	static constexpr uint64 MaxBufferBytes = 64ull * 1024 * 1024; // 主画面用の階層バッファの実割当上限。
};
