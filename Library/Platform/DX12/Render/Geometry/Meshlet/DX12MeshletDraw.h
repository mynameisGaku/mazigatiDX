// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Render/GeometryDrawState.h"
#include "Library/Platform/System/WindowsInclude.h"
#include <d3d12.h>
#include <wrl/client.h>

class CDX12UploadArena;
struct FGraphicsPipelineDraw;
struct FDX12HierarchicalDepthSnapshot;

// 固定メッシュの範囲を順番に間接描画する。視錐台を渡した場合だけ、同じ命令列で各範囲の可視性を調べる。
class CDX12MeshletDraw
{
  public:
	// 1 回の記録に借りる範囲と、計算シェーダーへ渡す値。
	struct FPrepared
	{
		ID3D12Resource *Arguments = nullptr; // 間接描画の引数を含む GPU バッファ。
		uint64 ArgumentOffset = 0; // バッファの中で最初の引数が始まる位置。
		D3D12_GPU_VIRTUAL_ADDRESS CullInput = 0; // GPU で判定する範囲と境界球。0 なら判定済み。
		float32 ClipColumns[4][4] = {}; // ローカル座標からクリップ座標への変換の列。
		float32 Facing[4] = {}; // 符号付き投影面積の向き。ローカル座標 P で xyz + w * P になる。
		float32 FacingMagnitude[4] = {}; // 各係数を作る積の絶対値の和。相殺を含む丸め誤差を見積もる。
		float32 RasterError = 0.0f; // 画素格子への丸めによる正規化座標の誤差。0 なら法線コーンを使わない。
		D3D12_GPU_VIRTUAL_ADDRESS HierarchicalDepth = 0; // 元の深度を 2×2 から順に縮小した全段の先頭。
		uint32 DepthWidth = 0; // 元の深度画像の横幅。
		uint32 DepthHeight = 0; // 元の深度画像の高さ。
		uint32 CommandCount = 0; // 順序を保つために、見えない範囲も引数の数に含める。

		// この描画面に対応する、有効な最遠深度の参照と元寸法を設定する。
		void SetHierarchicalDepth( const FDX12HierarchicalDepthSnapshot &Depth );
	};

	// 描画器と同じ GPU を借りる。記録した命令の完了後まで、この描画器を保持する。
	void Initialize( ID3D12Device *InDevice );
	// 元の範囲全部を覆うことを検査し、引数またはその入力を転送する。断った場合は通常の描画を使える。
	bool Prepare( const FGraphicsPipelineDraw &Draw, uint64 IndexStride, CDX12UploadArena *UploadArena, uint64 Ticket, uint64 MaxUploadBytes, uint64 &UsedUploadBytes, FPrepared &Out, EGeometryCulling Culling = EGeometryCulling::None, const D3D12_VIEWPORT *Viewport = nullptr, const FDX12HierarchicalDepthSnapshot *HierarchicalDepth = nullptr ) const;
	// 要求と変換行列を検査し、深度を読むシェーダーを準備できれば true を返す。
	bool CanCullWithHierarchicalDepth( const FGraphicsPipelineDraw &Draw ) const;
	// 判定を使う場合だけ GPU に引数を書かせる。グラフィックス用の状態を束縛する前に呼ぶ。
	void RecordCulling( ID3D12GraphicsCommandList *Commands, const FPrepared &Batch ) const;
	// 呼び出し元が束縛した描画状態を使って間接描画し、一時バッファを次の記録で使える状態へ戻す。
	void RecordDraw( ID3D12GraphicsCommandList *Commands, const FPrepared &Batch ) const;

  private:
	// DRAW_INDEXED だけを含む、現在の描画状態を引き継ぐ命令の形式を作る。
	bool EnsureSignature() const;
	// 判定するシェーダーと、同じキューで使い回す引数バッファを初めて使うときに作る。
	bool EnsureCullPipeline() const;
	// 階層深度を読む版を初めて使うときに用意する。失敗した環境では視錐台だけを使う。
	bool EnsureDepthCullPipeline() const;

	ID3D12Device *Device = nullptr; // 親の描画器が所有する GPU。
	mutable bool bTriedSignature = false; // 利用できなかった場合に描画ごとに作り直さない。
	mutable bool bTriedDepthCullPipeline = false; // 階層深度を読む版の作成を試したか。
	mutable bool bTriedCullPipeline = false; // 判定用の資源の作成を試したか。
	mutable Microsoft::WRL::ComPtr<ID3D12CommandSignature> Signature; // 引数を通常の index 付き描画として解釈する形式。
	mutable Microsoft::WRL::ComPtr<ID3D12RootSignature> CullRoot; // 判定用の入力・出力とカメラの束縛。
	mutable Microsoft::WRL::ComPtr<ID3D12PipelineState> CullPipeline; // 境界球を判定し、引数を書くパイプライン。
	mutable Microsoft::WRL::ComPtr<ID3D12RootSignature> DepthCullRoot; // 通常の束縛に最遠深度の読み取りを加えた形式。
	mutable Microsoft::WRL::ComPtr<ID3D12PipelineState> DepthCullPipeline; // 遮蔽物の後ろまで調べる判定用パイプライン。
	mutable Microsoft::WRL::ComPtr<ID3D12Resource> CullArguments; // 同じ DIRECT キュー上で判定から描画まで使う引数の領域。
};
