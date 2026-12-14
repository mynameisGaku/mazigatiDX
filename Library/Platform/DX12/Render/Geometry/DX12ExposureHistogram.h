// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"
#include "Library/Platform/System/WindowsInclude.h"
#include <d3d12.h>
#include <wrl/client.h>

struct FSceneExposure;

// HDR の輝度を 64 区間で集計する。履歴は呼び出し側の描画先と視点に属する。
class CDX12ExposureHistogram
{
  public:
	// 最初の利用時に集計用の資源を用意する。準備できなければ以後は基本測光に戻す。
	bool Prepare( ID3D12Device* Device, D3D12_CPU_DESCRIPTOR_HANDLE OutputUav, D3D12_CPU_DESCRIPTOR_HANDLE OutputSrv );
	// 入力は計算用に遷移済みの HDR 画像。指定の百分率で測り、結果を画素シェーダーから読める状態で返す。
	void Measure( ID3D12GraphicsCommandList* Commands, ID3D12DescriptorHeap* Heap, D3D12_GPU_DESCRIPTOR_HANDLE Source, D3D12_GPU_DESCRIPTOR_HANDLE Output, const FSceneExposure& Exposure );

  private:
	// 2 段の計算パイプラインと作業用の表、結果 1 画素を作る。失敗時には記述子を書かない。
	bool Initialize( ID3D12Device* Device, D3D12_CPU_DESCRIPTOR_HANDLE OutputUav, D3D12_CPU_DESCRIPTOR_HANDLE OutputSrv );

	bool bAttempted = false; // 失敗した端末でフレームごとの再作成を避ける。
	bool bReady = false; // 計算資源がすべて有効か。
	Microsoft::WRL::ComPtr<ID3D12RootSignature> Root; // 入力画像、作業表、計算結果と百分率。
	Microsoft::WRL::ComPtr<ID3D12PipelineState> Build; // 群ごとの明るさの分布。
	Microsoft::WRL::ComPtr<ID3D12PipelineState> Reduce; // 画面全体の分布と測光区間の集計。
	Microsoft::WRL::ComPtr<ID3D12Resource> Partials; // 群ごとの対数輝度と重みの和。
	Microsoft::WRL::ComPtr<ID3D12Resource> Result; // 順応に渡す 1 画素。
};
