// SPDX-License-Identifier: MIT
#pragma once

#include "DX12HierarchicalDepthSnapshot.h"

// 描画先パスを所有する描画スレッドで、読み取れる深度から遮蔽判定に使う各段の最遠値を生成する。
class CDX12HierarchicalDepth
{
  public:
	// 単一サンプルの D32 を読める状態で渡す。バッファの予算を超えるときや準備失敗時は記録せず InOut を保つ。
	// InOut は空か、以前の使用が GPU 上で完了した再利用用の一組に限る。成功後は提出が完了するまでこの生成器と結果を保持する。
	bool Record( ID3D12Device *Device, ID3D12GraphicsCommandList *Commands, ID3D12Resource *Depth, uint64 MaxAllocationBytes, FDX12HierarchicalDepthSnapshot &InOut );
	// 所有する描画先が GPU の完了またはデバイス喪失を確認してから、生成用のパイプラインを解放する。
	void ResetAfterGPUIdle();

  private:
	// 指定した GPU で初めて必要になった時だけ生成シェーダーを準備する。
	bool PreparePipeline( ID3D12Device *Device );

	Microsoft::WRL::ComPtr<ID3D12RootSignature> Root; // 入力深度の SRV、書き込みバッファ、段ごとの定数を束縛する形式。
	Microsoft::WRL::ComPtr<ID3D12PipelineState> Pipeline; // 深度画像と前段の値を縮小するパイプライン。
	ID3D12Device *PipelineDevice = nullptr; // 上のパイプラインが属する GPU。所有者は描画先。
};
