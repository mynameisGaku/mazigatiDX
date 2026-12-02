// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Render/GeometryDrawState.h"
#include "Library/Core/Render/RenderTargetFormat.h"
#include "Library/Core/Collection/Map.h"
#include "Library/Platform/System/WindowsInclude.h"
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

// 描画状態から決まる、保管の見出し。利用者が決めた混ぜ方（Custom）の係数は、別の整数に入れる（0 なら、使っていない）。
struct FGeometryPipelineKey
{
	uint64 State = 0;
	uint32 Custom = 0;
	bool bSceneLinear = false; // 標準見た目の 3D の区間（線形の光の HDR の描画先）へ描く版
	ERenderTargetColorFormat Format = ERenderTargetColorFormat::RGBA8; // 区間の外で直接書き込む色の形式。
	bool operator==( const FGeometryPipelineKey &Other ) const { return State == Other.State && Custom == Other.Custom && bSceneLinear == Other.bSceneLinear && Format == Other.Format; }
};
FORCEINLINE uint32 GetTypeHash( const FGeometryPipelineKey &Key ) { return HashCombine( HashCombine( GetTypeHash( Key.State ), GetTypeHash( Key.Custom ) ), static_cast<uint32>( Key.Format ) * 2u + ( Key.bSceneLinear ? 1u : 0u ) ); }

// 固定の同次頂点用シェーダー・資源配置・描画状態を作成し、GPU完了まで所有する。
class CDX12GeometryPipelineStore
{
  public:
	// 同じGPU状態の所有者を複写しない。
	CDX12GeometryPipelineStore() = default;
	CDX12GeometryPipelineStore( const CDX12GeometryPipelineStore & ) = delete;
	CDX12GeometryPipelineStore &operator=( const CDX12GeometryPipelineStore & ) = delete;
	// 所有者がGPU完了を保証してから破棄する。
	~CDX12GeometryPipelineStore() = default;
	// 同じdeviceで頂点色と画像のシェーダーを用意する。二重初期化・作成失敗はfalse。
	bool Initialize( ID3D12Device *InDevice );
	// 状態に合うPSOを取得または作成する。未初期化・不正値・種類ごとに128個超過（従来の描画先の版と、3D の区間の版で、別に数える）・GPU失敗はnullptr。
	// bSceneLinear: 標準見た目の 3D の区間（Docs/R7_COLOR_SPACE.md）。描画先は線形の光の HDR（SceneLinearFormat）で、色は線形の光へ直して書き、
	// アルファは「3D が触れた割合」として残す（アルファ合成は over で積み、ほかは max）。2D のマスクとは組み合わせない（nullptr）
	// Format は直接書き込む描画先の形式。RGBA16F へ直接描くときは元の色とアルファ合成を使う。
	ID3D12PipelineState *GetOrCreatePipeline( const FGeometryDrawState &State, bool bTextured, bool bSceneLinear = false, ERenderTargetColorFormat Format = ERenderTargetColorFormat::RGBA8 );
	// 3D の区間の描画先の形式
	static constexpr DXGI_FORMAT SceneLinearFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
	// 描画時に資源配置を借りる。未初期化ではnullptr、参照はResetまで有効。
	ID3D12RootSignature *GetRootSignature() const;
	// GPU完了または喪失後に所有物を戻す。以後は再初期化が必要。
	void ResetAfterGPUIdle();

  private:
	// ComPtrの取得演算子をコンテナ操作と区別する、所有参照の値。
	struct FPipelineRecord
	{
		Microsoft::WRL::ComPtr<ID3D12PipelineState> Resource; // 状態ごとの作成済みPSO。
	};
	Microsoft::WRL::ComPtr<ID3D12Device> Device; // 作成先のGPU。
	Microsoft::WRL::ComPtr<ID3D12RootSignature> RootSignature; // t0画像とs0補間、マスクのt1とb0の配置。
	Microsoft::WRL::ComPtr<ID3DBlob> VertexShader, PixelShader, TexturedPixelShader; // 固定の28byte頂点を読む三つのバイナリ。
	Microsoft::WRL::ComPtr<ID3DBlob> MultiplyAlphaPixelShader, MultiplyAlphaTexturedPixelShader, MultiplyAlphaMaskedPixelShader, MultiplyAlphaMaskedTexturedPixelShader; // 色へアルファを掛けて乗算する（Blend が MultiplyAlpha）四つ。
	Microsoft::WRL::ComPtr<ID3DBlob> InvertedPixelShader, InvertedTexturedPixelShader, InvertedMaskedPixelShader, InvertedMaskedTexturedPixelShader; // 描く色を反転する（Blend が Invert）四つ。
	Microsoft::WRL::ComPtr<ID3DBlob> MaskedPixelShader, MaskedTexturedPixelShader; // 2Dのマスク（t1の画像の値で薄める）つきの二つ。
	Microsoft::WRL::ComPtr<ID3DBlob> LinearPixelShader, LinearTexturedPixelShader, LinearInvertedPixelShader, LinearInvertedTexturedPixelShader, LinearMultiplyAlphaPixelShader, LinearMultiplyAlphaTexturedPixelShader; // 3D の区間で、線形の光へ直して書く六つ。
	TMap<FGeometryPipelineKey, FPipelineRecord> Pipelines; // 深度・表裏・合成・画像・つなぎ方ごとのキャッシュ。
	int32 NumSceneLinearPipelines = 0; // Pipelines のうち、3D の区間の版の数（上限は、種類ごとに数える）。
	int32 NumFloatTargetPipelines = 0; // RGBA16F に直接書き込む描画状態の数。
};
