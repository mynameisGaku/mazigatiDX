// SPDX-License-Identifier: MIT
#include "DX12HierarchicalDepth.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Core/Types/Utility.h"
#include "MazigatiEngineShaderSources.generated.h"
#include <d3dcompiler.h>

namespace
{
	// 一つの段を作るシェーダーの定数。位置は深度値を一つと数えた要素番号。
	struct FReductionStep
	{
		uint32 Width; // 入力段の幅。
		uint32 Height; // 入力段の高さ。
		uint32 SourceBase; // 入力段の先頭。最初の段は元画像を読む印。
		uint32 DestBase; // 出力段の先頭。
	};
	static_assert( sizeof( FReductionStep ) == 4 * sizeof( uint32 ) ); // HierarchicalDepth.hlsl の定数とそろえる。

	// 別の GPU に属する資源や命令列を同じ生成処理へ渡さない。
	bool UsesDevice( ID3D12DeviceChild *Object, ID3D12Device *Device )
	{
		Microsoft::WRL::ComPtr<ID3D12Device> Actual; // この資源または命令列の所有元。
		return Object && SUCCEEDED( Object->GetDevice( IID_PPV_ARGS( &Actual ) ) ) && Actual.Get() == Device;
	}

	// 指定した深度画像の参照と、全段を格納するバッファを用意する。必要な割当量を予算と照合してから作成する。
	bool PrepareStorage( ID3D12Device *Device, ID3D12Resource *Depth, uint32 Width, uint32 Height, uint32 Elements, uint64 MaxBytes, FDX12HierarchicalDepthSnapshot &Snapshot )
	{
		D3D12_RESOURCE_DESC Desc = {}; // 各段を同じバッファの異なる範囲に詰める。
		Desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		Desc.Width = static_cast<uint64>( Elements ) * sizeof( uint32 );
		Desc.Height = 1;
		Desc.DepthOrArraySize = 1;
		Desc.MipLevels = 1;
		Desc.SampleDesc.Count = 1;
		Desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		Desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
		const uint64 Bytes = Device->GetResourceAllocationInfo( 0, 1, &Desc ).SizeInBytes; // 割当時の境界を含む実際の予算。
		if ( Bytes == 0 || Bytes == TNumericLimits<uint64>::Max() || Bytes > MaxBytes )
		{
			return false;
		}
		const bool bReuse = Snapshot.Width == Width && Snapshot.Height == Height && Snapshot.AllocationBytes == Bytes && Snapshot.SourceHeap && UsesDevice( Snapshot.Buffer.Get(), Device ); // 完了済みの同じ寸法の組だけ再利用する。
		if ( !bReuse )
		{
			FDX12HierarchicalDepthSnapshot Created; // 両方の資源がそろうまで呼び出し元に反映しない。
			D3D12_HEAP_PROPERTIES Heap = {}; // GPU 上に置く一時バッファ。
			Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
			Heap.CreationNodeMask = 1;
			Heap.VisibleNodeMask = 1;
			D3D12_DESCRIPTOR_HEAP_DESC HeapDesc = {}; // 同じ命令の記録中に参照先を書き換えない、元深度専用の記述子。
			HeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
			HeapDesc.NumDescriptors = 1;
			HeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
			if ( FAILED( Device->CreateCommittedResource( &Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS( &Created.Buffer ) ) ) || FAILED( Device->CreateDescriptorHeap( &HeapDesc, IID_PPV_ARGS( &Created.SourceHeap ) ) ) )
			{
				return false;
			}
			Created.Width = Width;
			Created.Height = Height;
			Created.AllocationBytes = Bytes;
			Snapshot = MoveTemp( Created );
		}
		if ( Snapshot.SourceDepth.Get() != Depth )
		{
			D3D12_SHADER_RESOURCE_VIEW_DESC View = {}; // D32 と同じ資源を浮動小数点の通常画像として読む。
			View.Format = DXGI_FORMAT_R32_FLOAT;
			View.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			View.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			View.Texture2D.MipLevels = 1;
			Device->CreateShaderResourceView( Depth, &View, Snapshot.SourceHeap->GetCPUDescriptorHandleForHeapStart() );
			Snapshot.SourceDepth = Depth;
		}
		return true;
	}
}

void CDX12HierarchicalDepth::ResetAfterGPUIdle()
{
	Pipeline.Reset();
	Root.Reset();
	PipelineDevice = nullptr;
}

bool CDX12HierarchicalDepth::PreparePipeline( ID3D12Device *Device )
{
	if ( PipelineDevice )
	{
		return PipelineDevice == Device && Pipeline != nullptr;
	}
	PipelineDevice = Device;
	const auto &Source = NEngineShaderSources::DX12_HierarchicalDepth; // EngineContent にある深度縮小シェーダー。
	Microsoft::WRL::ComPtr<ID3DBlob> Shader; // GPU に渡すバイトコード。
	if ( FAILED( D3DCompile( Source, sizeof( Source ) - 1, "HierarchicalDepth.hlsl", nullptr, nullptr, "ReduceDepthCS", "cs_5_0", 0, 0, &Shader, nullptr ) ) )
	{
		return false;
	}
	D3D12_DESCRIPTOR_RANGE Range = {}; // 元深度の画像 1 枚を t0 に束縛する。
	Range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	Range.NumDescriptors = 1;
	D3D12_ROOT_PARAMETER Parameters[3] = {}; // 元画像 t0、全段の生バッファ u0、段の位置 b0 の順。
	Parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	Parameters[0].DescriptorTable = { 1, &Range };
	Parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
	Parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	Parameters[2].Constants.Num32BitValues = sizeof( FReductionStep ) / sizeof( uint32 );
	D3D12_ROOT_SIGNATURE_DESC RootDesc = {}; // 画像以外は命令列に直接束縛する。
	RootDesc.NumParameters = 3;
	RootDesc.pParameters = Parameters;
	Microsoft::WRL::ComPtr<ID3DBlob> Serialized; // ルート署名を生成するためのバイト列。
	if ( FAILED( D3D12SerializeRootSignature( &RootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &Serialized, nullptr ) ) || FAILED( Device->CreateRootSignature( 0, Serialized->GetBufferPointer(), Serialized->GetBufferSize(), IID_PPV_ARGS( &Root ) ) ) )
	{
		return false;
	}
	D3D12_COMPUTE_PIPELINE_STATE_DESC PipelineDesc = {}; // どの縮小段にも同じプログラムを使う。
	PipelineDesc.pRootSignature = Root.Get();
	PipelineDesc.CS = { Shader->GetBufferPointer(), Shader->GetBufferSize() };
	return SUCCEEDED( Device->CreateComputePipelineState( &PipelineDesc, IID_PPV_ARGS( &Pipeline ) ) );
}

bool CDX12HierarchicalDepth::Record( ID3D12Device *Device, ID3D12GraphicsCommandList *Commands, ID3D12Resource *Depth, uint64 MaxAllocationBytes, FDX12HierarchicalDepthSnapshot &InOut )
{
	if ( !Device || !Depth || !Commands || Commands->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT || MaxAllocationBytes == 0 || !UsesDevice( Depth, Device ) || !UsesDevice( Commands, Device ) )
	{
		return false;
	}
	const D3D12_RESOURCE_DESC Source = Depth->GetDesc(); // このパスで実際に使う DSV と共有されたテクスチャ。
	if ( Source.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || Source.Format != DXGI_FORMAT_R32_TYPELESS || !( Source.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL ) || ( Source.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE ) || Source.SampleDesc.Count != 1 || Source.DepthOrArraySize != 1 || Source.MipLevels != 1 || Source.Width == 0 || Source.Width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || Source.Height == 0 || Source.Height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION )
	{
		return false;
	}
	uint32 Width = static_cast<uint32>( Source.Width ); // 次に読む段の幅。
	uint32 Height = Source.Height; // 次に読む段の高さ。
	uint32 SourceBase = TNumericLimits<uint32>::Max(); // 最初の段は元画像を直接読む。
	uint32 Elements = 0; // 現在までの各段の画素数の合計。最大 16384×16384 の入力でも 32 ビットに収まる。
	FReductionStep Steps[D3D12_REQ_MIP_LEVELS]; // 最初の段から 1×1 の段までの生成順。
	uint32 Count = 0; // 生成する段数。
	do
	{
		Steps[Count++] = { Width, Height, SourceBase, Elements };
		SourceBase = Elements;
		Width = ( Width + 1 ) / 2;
		Height = ( Height + 1 ) / 2;
		Elements += Width * Height;
	}
	while ( Width > 1 || Height > 1 );
	if ( !PreparePipeline( Device ) || !PrepareStorage( Device, Depth, static_cast<uint32>( Source.Width ), Source.Height, Elements, MaxAllocationBytes, InOut ) )
	{
		return false;
	}
	D3D12_RESOURCE_BARRIER Transition = {}; // 完了済みのバッファも、新しい命令列では COMMON から使う。
	Transition.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	Transition.Transition = { InOut.Buffer.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS };
	Commands->ResourceBarrier( 1, &Transition );
	ID3D12DescriptorHeap *Heap = InOut.SourceHeap.Get(); // 元深度だけを指すヒープを束縛する。
	Commands->SetDescriptorHeaps( 1, &Heap );
	Commands->SetComputeRootSignature( Root.Get() );
	Commands->SetPipelineState( Pipeline.Get() );
	Commands->SetComputeRootDescriptorTable( 0, Heap->GetGPUDescriptorHandleForHeapStart() );
	Commands->SetComputeRootUnorderedAccessView( 1, InOut.GetGpuAddress() );
	D3D12_RESOURCE_BARRIER BetweenLevels = {}; // 次の段が前の書き込み全体を読めるようにする。
	BetweenLevels.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	BetweenLevels.UAV.pResource = InOut.Buffer.Get();
	for ( uint32 Index = 0; Index < Count; ++Index )
	{
		if ( Index != 0 )
		{
			Commands->ResourceBarrier( 1, &BetweenLevels );
		}
		const FReductionStep &Step = Steps[Index]; // 1 スレッドが元の 2×2、1 グループが元の 16×16 を覆う。
		Commands->SetComputeRoot32BitConstants( 2, sizeof( Step ) / sizeof( uint32 ), &Step, 0 );
		Commands->Dispatch( ( Step.Width + 15 ) / 16, ( Step.Height + 15 ) / 16, 1 );
	}
	Transition.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
	Transition.Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	Commands->ResourceBarrier( 1, &Transition );
	return true;
}
