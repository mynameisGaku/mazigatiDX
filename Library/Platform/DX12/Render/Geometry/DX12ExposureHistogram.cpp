// SPDX-License-Identifier: MIT
#include "DX12ExposureHistogram.h"
#include "MazigatiEngineShaderSources.generated.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Render/SceneExposure.h"
#include <d3dcompiler.h>

DEFINE_LOG_CATEGORY_STATIC( LogDX12ExposureHistogram, Log )

bool CDX12ExposureHistogram::Prepare( ID3D12Device* Device, D3D12_CPU_DESCRIPTOR_HANDLE OutputUav, D3D12_CPU_DESCRIPTOR_HANDLE OutputSrv )
{
	if ( !bAttempted )
	{
		bAttempted = true;
		bReady = Initialize( Device, OutputUav, OutputSrv );
		if ( !bReady )
		{
			// 途中まで用意した資源を残さない。失敗した時点ではまだ GPU に渡していない。
			LOG( LogDX12ExposureHistogram, Warning, "Weighted metering unavailable. Using unmasked basic metering." );
			Root.Reset();
			Build.Reset();
			Reduce.Reset();
			Partials.Reset();
			Result.Reset();
		}
	}
	return bReady;
}

bool CDX12ExposureHistogram::Initialize( ID3D12Device* Device, D3D12_CPU_DESCRIPTOR_HANDLE OutputUav, D3D12_CPU_DESCRIPTOR_HANDLE OutputSrv )
{
	D3D12_DESCRIPTOR_RANGE Input = {}; // t0 は現在の視点の HDR 画像。
	Input.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	Input.NumDescriptors = 1;
	D3D12_DESCRIPTOR_RANGE Output = {}; // u1 は次の順応処理が読む測光結果。
	Output.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
	Output.BaseShaderRegister = 1;
	Output.NumDescriptors = 1;
	D3D12_ROOT_PARAMETER Parameters[4] = {}; // u0 の作業表だけはバッファーの先頭を直接渡す。
	Parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	Parameters[0].DescriptorTable = { 1, &Input };
	Parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
	Parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	Parameters[2].DescriptorTable = { 1, &Output };
	Parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	static_assert( FSceneMeteringMask::Size == 12 && FSceneMeteringMask::WordCount == 36 ); // ExposureHistogram.hlsl の 9 個の uint4 と一致させる。
	Parameters[3].Constants.Num32BitValues = 4 + FSceneMeteringMask::WordCount;
	D3D12_ROOT_SIGNATURE_DESC Signature = {}; // どちらの計算でも同じ資源を使う。
	Signature.NumParameters = 4;
	Signature.pParameters = Parameters;
	Microsoft::WRL::ComPtr<ID3DBlob> Serialized; // 端末に登録する形式へ変換した引数の定義。
	if ( FAILED( D3D12SerializeRootSignature( &Signature, D3D_ROOT_SIGNATURE_VERSION_1, &Serialized, nullptr ) ) || FAILED( Device->CreateRootSignature( 0, Serialized->GetBufferPointer(), Serialized->GetBufferSize(), IID_PPV_ARGS( &Root ) ) ) )
	{
		return false;
	}
	const auto MakePipeline = [&]( const char* Entry, Microsoft::WRL::ComPtr<ID3D12PipelineState>& Pipeline )
	{
		const auto& Source = NEngineShaderSources::DX12_ExposureHistogram; // エンジンに同梱した計算シェーダー。
		Microsoft::WRL::ComPtr<ID3DBlob> Shader; // この処理の実行コード。
		Microsoft::WRL::ComPtr<ID3DBlob> Diagnostics; // コンパイルに失敗した箇所。
		if ( FAILED( D3DCompile( Source, sizeof( Source ) - 1, "ExposureHistogram", nullptr, nullptr, Entry, "cs_5_0", 0, 0, &Shader, &Diagnostics ) ) )
		{
			LOG( LogDX12ExposureHistogram, Warning, "%s: %s", Entry, Diagnostics ? static_cast<const char*>( Diagnostics->GetBufferPointer() ) : "compile failed" );
			return false;
		}
		D3D12_COMPUTE_PIPELINE_STATE_DESC Desc = {}; // 画面分割の集計と全体の集計を別々に準備する。
		Desc.pRootSignature = Root.Get();
		Desc.CS = { Shader->GetBufferPointer(), Shader->GetBufferSize() };
		return SUCCEEDED( Device->CreateComputePipelineState( &Desc, IID_PPV_ARGS( &Pipeline ) ) );
	};
	if ( !MakePipeline( "BuildCS", Build ) || !MakePipeline( "ReduceCS", Reduce ) )
	{
		return false;
	}
	D3D12_HEAP_PROPERTIES Heap = {}; // CPU には読み戻さず GPU 上だけで使う。
	Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC Buffer = {}; // 16 × 16 群、各 64 区間、対数の和と重みの和で 128 KiB。
	Buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	Buffer.Width = 16 * 16 * 64 * 2 * sizeof( float32 );
	Buffer.Height = 1;
	Buffer.DepthOrArraySize = 1;
	Buffer.MipLevels = 1;
	Buffer.SampleDesc.Count = 1;
	Buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	Buffer.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	// バッファーは COMMON で作成し、最初の計算で書き込み用に自動遷移させる。
	if ( FAILED( Device->CreateCommittedResource( &Heap, D3D12_HEAP_FLAG_NONE, &Buffer, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS( &Partials ) ) ) )
	{
		return false;
	}
	D3D12_RESOURCE_DESC Texture = {}; // 既存の順応処理と共通の形式。
	Texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	Texture.Width = 1;
	Texture.Height = 1;
	Texture.DepthOrArraySize = 1;
	Texture.MipLevels = 1;
	Texture.Format = DXGI_FORMAT_R32G32_FLOAT;
	Texture.SampleDesc.Count = 1;
	Texture.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	if ( FAILED( Device->CreateCommittedResource( &Heap, D3D12_HEAP_FLAG_NONE, &Texture, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS( &Result ) ) ) )
	{
		return false;
	}
	Device->CreateUnorderedAccessView( Result.Get(), nullptr, nullptr, OutputUav );
	Device->CreateShaderResourceView( Result.Get(), nullptr, OutputSrv );
	return true;
}

void CDX12ExposureHistogram::Measure( ID3D12GraphicsCommandList* Commands, ID3D12DescriptorHeap* Heap, D3D12_GPU_DESCRIPTOR_HANDLE Source, D3D12_GPU_DESCRIPTOR_HANDLE Output, const FSceneExposure& Exposure )
{
	D3D12_RESOURCE_BARRIER Write = {}; // 前の視点が読んだ 1 画素を再利用する。
	Write.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	Write.Transition.pResource = Result.Get();
	Write.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	Write.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
	Commands->ResourceBarrier( 1, &Write );
	Commands->SetDescriptorHeaps( 1, &Heap );
	Commands->SetComputeRootSignature( Root.Get() );
	Commands->SetComputeRootDescriptorTable( 0, Source );
	Commands->SetComputeRootUnorderedAccessView( 1, Partials->GetGPUVirtualAddress() );
	Commands->SetComputeRootDescriptorTable( 2, Output );
	const bool bTrim = Exposure.Mode == ESceneExposureMode::Histogram; // 基本測光にマスクだけを指定したときは分布全体を使う。
	const float32 Bounds[4] = { bTrim ? Exposure.AutoLowPercent * 0.01f : 0.0f, bTrim ? Exposure.AutoHighPercent * 0.01f : 1.0f, Exposure.MeteringMask.IsWhite() ? 0.0f : 1.0f, 0.0f }; // 先頭の 4 枠の直後に重みを置く。
	Commands->SetComputeRoot32BitConstants( 3, 4, Bounds, 0 );
	Commands->SetComputeRoot32BitConstants( 3, FSceneMeteringMask::WordCount, Exposure.MeteringMask.Packed, 4 );
	Commands->SetPipelineState( Build.Get() );
	Commands->Dispatch( 16, 16, 1 );
	D3D12_RESOURCE_BARRIER Table = {}; // 全群が書き終えた表を次の計算で読む。
	Table.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	Table.UAV.pResource = Partials.Get();
	Commands->ResourceBarrier( 1, &Table );
	Commands->SetPipelineState( Reduce.Get() );
	Commands->Dispatch( 1, 1, 1 );
	// 次の視点の書き込みは集計の完了後。測光結果はこの視点の順応処理に渡す。
	Write.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
	Write.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	const D3D12_RESOURCE_BARRIER Finish[2] = { Table, Write }; // 作業表の再利用と結果の読み出しを同時に許可する。
	Commands->ResourceBarrier( 2, Finish );
}
