// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Render/IComputePipelineResources.h"
#include "Library/Core/Collection/Map.h"
#include "DX12ComputePipelineBinding.h"

struct ID3D12ShaderReflection;

// DXBC と DXIL の compute プログラムを検査し、GPU の実行状態を所有する。
class CDX12ComputePipelineStore : public IComputePipelineResources
{
  public:
	// 所有するプログラムの番号とGPU参照を複写しない。
	CDX12ComputePipelineStore() = default;
	CDX12ComputePipelineStore( const CDX12ComputePipelineStore & ) = delete;
	CDX12ComputePipelineStore &operator=( const CDX12ComputePipelineStore & ) = delete;
	// 所有者はGPU完了またはデバイス喪失を保証してから破棄する。
	~CDX12ComputePipelineStore() override;
	// プログラムの作成先を固定する。二重初期化・無効なデバイスはfalse。
	bool Initialize( ID3D12Device *InDevice );
	// 提出済みのGPU処理の完了後に、登録解除したプログラムだけを回収する。
	void CollectAfterGPUIdle();
	// GPU完了またはデバイス喪失後に全資源を戻し、以後は再初期化を必要とする。
	void ResetAfterGPUIdle();
	// バイナリ・段・slotの一致を確認してからGPU資源を作る。失敗時は無効値。
	FComputePipelineHandle CreateComputePipeline( TArrayView<const uint8> Bytecode, TArrayView<const FComputeBufferSlot> Slots ) override;
	// バッファとRGBA8画像の宣言を照合する。合計1〜16個、用途違い・未対応は無効値。
	FComputePipelineHandle CreateComputePipelineWithTextures( TArrayView<const uint8> Bytecode, TArrayView<const FComputeBufferSlot> Slots, TArrayView<const FComputeTextureSlot> TextureSlots ) override;
	// 画像に加えて、プログラムに固定するsamplerの宣言も照合する。合計の上限は画像と同じで、samplerは最大8個。
	FComputePipelineHandle CreateComputePipelineWithSamplers( TArrayView<const uint8> Bytecode, TArrayView<const FComputeBufferSlot> BufferSlots, TArrayView<const FComputeTextureSlot> TextureSlots, TArrayView<const FComputeSamplerSlot> SamplerSlots ) override;
	// 番号だけを無効にし、実体は提出完了後へ解放を延期する。
	void ReleaseComputePipeline( FComputePipelineHandle Pipeline ) override;
	// 命令の記録先と同じデバイスを使っているか確認する。
	bool UsesDevice( ID3D12Device *InDevice ) const;
	// 有効なプログラムを完了まで保持できる参照として渡す。失敗時はOutを保つ。
	bool AcquirePipeline( FComputePipelineHandle Pipeline, FDX12ComputePipelineBinding &Out ) const;

  private:
	// 宣言とバイナリの検査が終わってからGPUへ渡す。失敗時はOutを保つ。
	bool Build( TArrayView<const uint8> Bytecode, TArrayView<const FComputeBufferSlot> Slots, TArrayView<const FComputeTextureSlot> TextureSlots, TArrayView<const FComputeSamplerSlot> SamplerSlots, FDX12ComputePipelineBinding &Out );
	// DXBC は従来の反射、DXIL は DXC を使って、バイナリの要求資源を読み取る。失敗時は false。
	bool ReflectShader( TArrayView<const uint8> Bytecode, bool bDxil, Microsoft::WRL::ComPtr<ID3D12ShaderReflection> &Out );
	HMODULE DxCompiler = nullptr; // DXIL を使うときだけ読み込み、反射オブジェクトより長く保持する。
	Microsoft::WRL::ComPtr<ID3D12Device> Device; // 実行状態を作るデバイス。
	TMap<uint64, FDX12ComputePipelineBinding> Pipelines; // 有効な番号ごとのGPU実体。
	TArray<FDX12ComputePipelineBinding> Retired; // GPU完了後まで残す登録解除済みの実体。
	static constexpr int32 MaxPipelines = 64; // 登録解除済みを含む保持数の上限。
	static constexpr int32 MaxBytecodeBytes = 4 * 1024 * 1024; // 一つのバイナリの上限。
	static constexpr int32 MaxSlots = 16; // 一つのプログラムに渡すバッファと画像の合計数の上限。
	static constexpr uint32 MaxTextureArray = 8; // 書き込み画像の配列の要素数の上限。
	static constexpr int32 MaxSamplers = 8; // 一つのプログラムに固定するsamplerの数の上限。
	static constexpr uint32 MaxSamplerBinding = 16; // sレジスタの番号の上限（この値未満）。
};
