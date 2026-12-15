// SPDX-License-Identifier: MIT
#include "MazigatiEngineShaderSources.generated.h"
#include "DX12RenderTargetPass.h"
#include "Library/Platform/DX12/Resource/Texture/DX12TextureCopy.h"
#include "Library/Platform/DX12/Pipeline/Graphics/DX12GraphicsPipelineStore.h"
#include "Library/Platform/DX12/Resource/Buffer/DX12BufferStore.h"
#include "Library/Platform/DX12/Resource/Timestamp/DX12GpuSegmentTimer.h"
#include "Library/Platform/DX12/Resource/Timestamp/DX12TimestampStore.h"
#include "Library/Platform/DX12/Resource/Upload/DX12UploadArena.h"
#include "Library/Core/Profiler/ProfilerScope.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Platform/System/CommandLine.h"
#include <d3dcompiler.h>
#include <memory>

CDX12RenderTargetPass::~CDX12RenderTargetPass()
{
	while ( !TryShutdown( 1000 ) )
	{
		Sleep( 1 );
	}
}

bool CDX12RenderTargetPass::Initialize( ID3D12Device *InDevice, ID3D12CommandQueue *InQueue, CDX12TextureStore &InTextures, IRenderTextRasterizer &InText, ID3D12DescriptorHeap *InImageHeap, CDX12BufferStore *InBuffers, CDX12GraphicsPipelineStore *InGraphicsPipelines, CDX12TimestampStore *InTimestamps, CDX12UploadArena *InUploadArena, CDX12GpuSegmentTimer *InSegmentTimer )
{
	if ( Device || bClosing || !InDevice || !InQueue || InQueue->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT || !InTextures.UsesDeviceAndQueue( InDevice, InQueue ) || ( InBuffers && !InBuffers->UsesDeviceAndQueue( InDevice, InQueue ) ) || ( InGraphicsPipelines && !InGraphicsPipelines->UsesDevice( InDevice ) ) || ( InTimestamps && !InTimestamps->UsesDeviceAndQueue( InDevice, InQueue ) ) || ( InUploadArena && !InUploadArena->UsesDeviceAndQueue( InDevice, InQueue ) ) )
	{
		return false;
	}
	Microsoft::WRL::ComPtr<ID3D12Device> QueueDevice, HeapDevice; // 異なるGPUのキューやヒープを混在させない。
	if ( FAILED( InQueue->GetDevice( IID_PPV_ARGS( &QueueDevice ) ) ) || QueueDevice.Get() != InDevice || FAILED( InDevice->GetDeviceRemovedReason() ) )
	{
		return false;
	}
	if ( InImageHeap && ( FAILED( InImageHeap->GetDevice( IID_PPV_ARGS( &HeapDevice ) ) ) || HeapDevice.Get() != InDevice || InImageHeap->GetDesc().Type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV || !( InImageHeap->GetDesc().Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE ) ) )
	{
		return false;
	}
	if ( !Completion.Initialize( InDevice, InQueue ) || FAILED( InDevice->CreateFence( 0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS( &Fence ) ) ) )
	{
		Completion.ResetAfterGPUIdle();
		Fence.Reset();
		return false;
	}
	Device = InDevice;
	Queue = InQueue;
	Textures = &InTextures;
	Text = &InText;
	ImageHeap = InImageHeap;
	Buffers = InBuffers;
	GraphicsPipelines = InGraphicsPipelines;
	Timestamps = InTimestamps;
	UploadArena = InUploadArena;
	SegmentTimer = InSegmentTimer;
	bHealthy = true;
	return true;
}

bool CDX12RenderTargetPass::CollectCompleted()
{
	if ( !bHealthy || !Device || !Fence )
	{
		return false;
	}
	const uint64 Completed = Fence->GetCompletedValue(); // 最大値はデバイス喪失を表す。
	if ( Completed == TNumericLimits<uint64>::Max() || FAILED( Device->GetDeviceRemovedReason() ) )
	{
		bHealthy = false;
		return false;
	}
	RecycleRecordings( Completed );
	Pending.RemoveAll( [Completed]( const FSubmissionRecord& Record ) { return Record.Value <= Completed; } );
	return true;
}

bool CDX12RenderTargetPass::EnsureSubmissionCapacity()
{
	if ( !CollectCompleted() )
	{
		return false;
	}
	if ( Pending.Num() < MaxPending )
	{
		return true;
	}

	PROFILE_SCOPE_OWNER( NProfileCategory::Platform, "DX12RenderTargetPass", "WaitOldestSubmission" );
	// 提出順を保ったまま完了分を除いている。残りのGPU処理やキューの末尾は待たない。
	const uint64 Oldest = Pending[0].Value; // 一枠空く最初の完了番号。
	return Completion.WaitForSubmission( Fence.Get(), Oldest ) && CollectCompleted() && Pending.Num() < MaxPending;
}

void CDX12RenderTargetPass::RecycleRecordings( uint64 Completed )
{
	for ( FSubmissionRecord &Record : Pending )
	{
		if ( Record.Value <= Completed && Record.HierarchicalDepth.Buffer )
		{
			ReusableHierarchicalDepth = MoveTemp( Record.HierarchicalDepth );
			ReusableHierarchicalDepth.SourceDepth.Reset(); // 登録解除後の深度画像を再利用の置き場に残さない。
		}
		if ( Record.Value <= Completed && Record.Allocator && Record.Commands && FreeRecordings.Num() < MaxFreeRecordings )
		{
			FRecordingSet Free; // 完了したので、Resetして使い回せる。
			Free.Allocator = MoveTemp( Record.Allocator );
			Free.Commands = MoveTemp( Record.Commands );
			FreeRecordings.Add( MoveTemp( Free ) );
		}
	}
}

bool CDX12RenderTargetPass::AcquireRecording( Microsoft::WRL::ComPtr<ID3D12CommandAllocator> &OutAllocator, Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> &OutCommands )
{
	while ( !FreeRecordings.IsEmpty() )
	{
		FRecordingSet Free = FreeRecordings.Pop();
		if ( SUCCEEDED( Free.Allocator->Reset() ) && SUCCEEDED( Free.Commands->Reset( Free.Allocator.Get(), nullptr ) ) )
		{
			OutAllocator = MoveTemp( Free.Allocator );
			OutCommands = MoveTemp( Free.Commands );
			return true;
		}
	}
	return SUCCEEDED( Device->CreateCommandAllocator( D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS( &OutAllocator ) ) ) && SUCCEEDED( Device->CreateCommandList( 0, D3D12_COMMAND_LIST_TYPE_DIRECT, OutAllocator.Get(), nullptr, IID_PPV_ARGS( &OutCommands ) ) );
}

void CDX12RenderTargetPass::BeginFrameAfterGPUIdle()
{
	InitializedDepths.Reset();
	CollectAfterGPUIdle();
}

void CDX12RenderTargetPass::CollectAfterGPUIdle()
{
	RecycleRecordings( TNumericLimits<uint64>::Max() ); // GPUが空なので、全部を再利用できる。
	Pending.Reset();
	bHealthy = Device && SUCCEEDED( Device->GetDeviceRemovedReason() );
}

void CDX12RenderTargetPass::ResetAfterGPUIdle()
{
	if ( bActive && Textures )
	{
		Textures->EndRenderTargetPass();
	}
	if ( SegmentTimer )
	{
		SegmentTimer->DiscardSegment( CDX12GpuSegmentTimer::ESegment::Pass );
	}
	if ( Timestamps && ActiveTimestampBatchId != 0 )
	{
		Timestamps->AbortBatch( ActiveTimestampBatchId );
		ActiveTimestampBatchId = 0;
	}
	delete Renderer;
	Renderer = nullptr;
	Pending.Reset();
	ActiveHierarchicalDepth = {};
	ReusableHierarchicalDepth = {};
	InitializedDepths.Empty();
	ActiveDepthHandle = {};
	bClearDepthOnBegin = false;
	HierarchicalDepthBuilder.ResetAfterGPUIdle();
	FreeRecordings.Reset();
	FallbackDepths.Reset();
	CurrentCommands.Reset();
	CurrentAllocator.Reset();
	ActiveColors.Reset();
	ActiveDepth = FDX12TextureBinding();
	FallbackDepth.Reset();
	FallbackDepthHeap.Reset();
	DepthClearPipeline.Reset();
	DepthClearRoot.Reset();
	ColorClearPipeline.Reset();
	ColorClearPipeline16F.Reset();
	ColorClearPipelineR32F.Reset();
	ColorClearRoot.Reset();
	Fence.Reset();
	Completion.ResetAfterGPUIdle();
	Queue.Reset();
	Device.Reset();
	Textures = nullptr;
	Text = nullptr;
	ImageHeap = nullptr;
	Buffers = nullptr;
	GraphicsPipelines = nullptr;
	Timestamps = nullptr;
	UploadArena = nullptr;
	SegmentTimer = nullptr;
	ActiveTimestampBatchId = 0;
	NextFenceValue = 0;
	FallbackClearDepth = 1.0f;
	FallbackWidth = FallbackHeight = 0;
	bFallbackInitialized = false;
	bUsingExternalDepth = false;
	bRecordClearFailed = false;
	bActive = false;
	bHealthy = false;
	bClosing = false;
}

bool CDX12RenderTargetPass::TryShutdown( uint32 TimeoutMs )
{
	if ( TimeoutMs > 60000 )
	{
		return false;
	}
	bClosing = true;
	if ( Device && Completion.IsInitialized() && !Completion.Wait( TimeoutMs ) && SUCCEEDED( Device->GetDeviceRemovedReason() ) )
	{
		return false;
	}
	ResetAfterGPUIdle();
	return true;
}

bool CDX12RenderTargetPass::PrepareFallbackDepth( int32 Width, int32 Height, float32 ClearDepth )
{
	if ( FallbackDepth && FallbackDepthHeap && FallbackWidth == Width && FallbackHeight == Height )
	{
		return true;
	}
	for ( const FFallbackDepthEntry &Entry : FallbackDepths )
	{
		if ( Entry.Width == Width && Entry.Height == Height )
		{
			// 寸法の違うパスから戻ってきた。作り直さずに、前に作った深度を使う（内容は不定なので、新しく作ったときと同じく、一度初期化する）。
			FallbackDepth = Entry.Depth;
			FallbackDepthHeap = Entry.Heap;
			FallbackWidth = Width;
			FallbackHeight = Height;
			FallbackClearDepth = Entry.ClearDepth;
			bFallbackInitialized = false;
			return true;
		}
	}
	D3D12_DESCRIPTOR_HEAP_DESC HeapDesc = {}; // 内部深度用のCPU DSVヒープ。
	HeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
	HeapDesc.NumDescriptors = 1;
	D3D12_HEAP_PROPERTIES Heap = {}; // GPU専用の深度領域。
	Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC Desc = {}; // D32_FLOATの内部深度。
	Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	Desc.Width = Width;
	Desc.Height = Height;
	Desc.DepthOrArraySize = Desc.MipLevels = Desc.SampleDesc.Count = 1;
	Desc.Format = DXGI_FORMAT_D32_FLOAT;
	Desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
	D3D12_CLEAR_VALUE ClearValue = {}; // 要求された初期深度と一致させる。
	ClearValue.Format = Desc.Format;
	ClearValue.DepthStencil.Depth = ClearDepth;
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> NewHeap; // 失敗時に既存の深度を壊さない。
	Microsoft::WRL::ComPtr<ID3D12Resource> NewDepth; // 新しい内部深度。
	if ( FAILED( Device->CreateDescriptorHeap( &HeapDesc, IID_PPV_ARGS( &NewHeap ) ) ) || FAILED( Device->CreateCommittedResource( &Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_DEPTH_WRITE, &ClearValue, IID_PPV_ARGS( &NewDepth ) ) ) )
	{
		return false;
	}
	Device->CreateDepthStencilView( NewDepth.Get(), nullptr, NewHeap->GetCPUDescriptorHandleForHeapStart() );
	FFallbackDepthEntry Added; // 次に同じ寸法のパスが来たときのために覚える。
	Added.Width = Width;
	Added.Height = Height;
	Added.ClearDepth = ClearDepth;
	Added.Depth = NewDepth;
	Added.Heap = NewHeap;
	int64 TotalBytes = static_cast<int64>( Width ) * Height * 4; // D32は1画素4バイト。
	for ( const FFallbackDepthEntry &Entry : FallbackDepths )
	{
		TotalBytes += static_cast<int64>( Entry.Width ) * Entry.Height * 4;
	}
	while ( !FallbackDepths.IsEmpty() && ( FallbackDepths.Num() >= MaxFallbackDepths || TotalBytes > MaxFallbackDepthBytes ) )
	{
		TotalBytes -= static_cast<int64>( FallbackDepths[0].Width ) * FallbackDepths[0].Height * 4; // 一番古いものを手放す（提出中のパスは、自分で参照を持つ）。
		FallbackDepths.RemoveAt( 0 );
	}
	FallbackDepths.Add( MoveTemp( Added ) );
	FallbackDepth = MoveTemp( NewDepth );
	FallbackDepthHeap = MoveTemp( NewHeap );
	FallbackWidth = Width;
	FallbackHeight = Height;
	FallbackClearDepth = ClearDepth;
	bFallbackInitialized = false;
	return true;
}

bool CDX12RenderTargetPass::PrepareDepthClearPipeline()
{
	if ( DepthClearPipeline )
	{
		return true;
	}
	const auto& Shader = NEngineShaderSources::DX12_DepthClear; // 色描画先を変更せず深度だけを塗る。
	Microsoft::WRL::ComPtr<ID3DBlob> VS, Root; // 深度消去専用の小さなプログラム。
	D3D12_ROOT_PARAMETER Parameter = {}; // 1個の32bit浮動小数点深度。
	Parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	Parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	Parameter.Constants.Num32BitValues = 1;
	D3D12_ROOT_SIGNATURE_DESC Signature = {}; // 記述子ヒープを使わない最小構成。
	Signature.NumParameters = 1;
	Signature.pParameters = &Parameter;
	if ( FAILED( D3DCompile( Shader, sizeof( Shader ) - 1, "DepthClear", nullptr, nullptr, "VS", "vs_5_0", 0, 0, &VS, nullptr ) ) || FAILED( D3D12SerializeRootSignature( &Signature, D3D_ROOT_SIGNATURE_VERSION_1, &Root, nullptr ) ) || FAILED( Device->CreateRootSignature( 0, Root->GetBufferPointer(), Root->GetBufferSize(), IID_PPV_ARGS( &DepthClearRoot ) ) ) )
	{
		return false;
	}
	D3D12_GRAPHICS_PIPELINE_STATE_DESC State = {}; // 深度だけを上書きするPSO。
	State.pRootSignature = DepthClearRoot.Get();
	State.VS = { VS->GetBufferPointer(), VS->GetBufferSize() };
	State.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	State.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	State.RasterizerState.DepthClipEnable = TRUE;
	State.DepthStencilState.DepthEnable = TRUE;
	State.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
	State.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
	State.SampleMask = UINT_MAX;
	State.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	State.NumRenderTargets = 0;
	State.DSVFormat = DXGI_FORMAT_D32_FLOAT;
	State.SampleDesc.Count = 1;
	return SUCCEEDED( Device->CreateGraphicsPipelineState( &State, IID_PPV_ARGS( &DepthClearPipeline ) ) );
}

bool CDX12RenderTargetPass::ClearDepthWithShader( int32 Width, int32 Height, D3D12_CPU_DESCRIPTOR_HANDLE Dsv, float32 ClearDepth )
{
	if ( !CurrentCommands || !PrepareDepthClearPipeline() )
	{
		return false;
	}
	const D3D12_VIEWPORT Viewport = { 0, 0, static_cast<float>( Width ), static_cast<float>( Height ), 0, 1 }; // 深度全体を覆う。
	const D3D12_RECT Scissor = { 0, 0, Width, Height }; // クリップに依存しない全領域。
	CurrentCommands->OMSetRenderTargets( 0, nullptr, FALSE, &Dsv );
	CurrentCommands->RSSetViewports( 1, &Viewport );
	CurrentCommands->RSSetScissorRects( 1, &Scissor );
	CurrentCommands->SetGraphicsRootSignature( DepthClearRoot.Get() );
	CurrentCommands->SetGraphicsRoot32BitConstants( 0, 1, &ClearDepth, 0 );
	CurrentCommands->SetPipelineState( DepthClearPipeline.Get() );
	CurrentCommands->IASetPrimitiveTopology( D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
	CurrentCommands->DrawInstanced( 3, 1, 0, 0 );
	return true;
}

bool CDX12RenderTargetPass::PrepareColorClearPipeline( ERenderTargetColorFormat Format )
{
	Microsoft::WRL::ComPtr<ID3D12PipelineState> *TargetPipeline = std::addressof( ColorClearPipeline );
	DXGI_FORMAT DxgiFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
	if ( Format == ERenderTargetColorFormat::RGBA16F )
	{
		TargetPipeline = std::addressof( ColorClearPipeline16F );
		DxgiFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
	}
	else if ( Format == ERenderTargetColorFormat::R32Float )
	{
		TargetPipeline = std::addressof( ColorClearPipelineR32F );
		DxgiFormat = DXGI_FORMAT_R32_FLOAT;
	}
	if ( ColorClearRoot && *TargetPipeline )
	{
		return true;
	}
	const auto& Shader = NEngineShaderSources::DX12_ColorClear; // 最適化消去色と異なっても警告なしで全画面を塗る。
	Microsoft::WRL::ComPtr<ID3DBlob> VS, PS; // 任意色クリア専用の小さなプログラム。
	if ( FAILED( D3DCompile( Shader, sizeof( Shader ) - 1, "ColorClear", nullptr, nullptr, "VS", "vs_5_0", 0, 0, &VS, nullptr ) ) || FAILED( D3DCompile( Shader, sizeof( Shader ) - 1, "ColorClear", nullptr, nullptr, "PS", "ps_5_0", 0, 0, &PS, nullptr ) ) )
	{
		return false;
	}
	if ( !ColorClearRoot )
	{
		Microsoft::WRL::ComPtr<ID3DBlob> Root;
		D3D12_ROOT_PARAMETER Parameter = {}; // RGBAの4つの32bit定数。
		Parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		Parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		Parameter.Constants.Num32BitValues = 4;
		D3D12_ROOT_SIGNATURE_DESC Signature = {}; // 記述子ヒープを使わない最小構成。
		Signature.NumParameters = 1;
		Signature.pParameters = &Parameter;
		if ( FAILED( D3D12SerializeRootSignature( &Signature, D3D_ROOT_SIGNATURE_VERSION_1, &Root, nullptr ) ) || FAILED( Device->CreateRootSignature( 0, Root->GetBufferPointer(), Root->GetBufferSize(), IID_PPV_ARGS( &ColorClearRoot ) ) ) )
		{
			return false;
		}
	}
	D3D12_GRAPHICS_PIPELINE_STATE_DESC State = {}; // 深度へ触れず1枚のRTVだけを上書きするPSO。
	State.pRootSignature = ColorClearRoot.Get();
	State.VS = { VS->GetBufferPointer(), VS->GetBufferSize() };
	State.PS = { PS->GetBufferPointer(), PS->GetBufferSize() };
	State.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	State.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	State.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	State.RasterizerState.DepthClipEnable = TRUE;
	State.DepthStencilState.DepthEnable = FALSE;
	State.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	State.SampleMask = UINT_MAX;
	State.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	State.NumRenderTargets = 1;
	State.RTVFormats[0] = DxgiFormat;
	State.DSVFormat = DXGI_FORMAT_UNKNOWN;
	State.SampleDesc.Count = 1;
	return SUCCEEDED( Device->CreateGraphicsPipelineState( &State, IID_PPV_ARGS( TargetPipeline->GetAddressOf() ) ) );
}

bool CDX12RenderTargetPass::ClearColorWithShader( int32 Width, int32 Height, D3D12_CPU_DESCRIPTOR_HANDLE Rtv, FColor32 Color, ERenderTargetColorFormat Format )
{
	if ( !CurrentCommands || !PrepareColorClearPipeline( Format ) )
	{
		return false;
	}
	const float Values[4] = { Color.r / 255.0f, Color.g / 255.0f, Color.b / 255.0f, Color.a / 255.0f };
	const D3D12_VIEWPORT Viewport = { 0, 0, static_cast<float>( Width ), static_cast<float>( Height ), 0, 1 };
	const D3D12_RECT Scissor = { 0, 0, Width, Height };
	ID3D12PipelineState *Pipeline = ColorClearPipeline.Get();
	if ( Format == ERenderTargetColorFormat::RGBA16F )
	{
		Pipeline = ColorClearPipeline16F.Get();
	}
	else if ( Format == ERenderTargetColorFormat::R32Float )
	{
		Pipeline = ColorClearPipelineR32F.Get();
	}
	CurrentCommands->OMSetRenderTargets( 1, &Rtv, FALSE, nullptr );
	CurrentCommands->RSSetViewports( 1, &Viewport );
	CurrentCommands->RSSetScissorRects( 1, &Scissor );
	CurrentCommands->SetGraphicsRootSignature( ColorClearRoot.Get() );
	CurrentCommands->SetGraphicsRoot32BitConstants( 0, 4, Values, 0 );
	CurrentCommands->SetPipelineState( Pipeline );
	CurrentCommands->IASetPrimitiveTopology( D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
	CurrentCommands->DrawInstanced( 3, 1, 0, 0 );
	return true;
}

bool CDX12RenderTargetPass::ClearColorAttachment( const FDX12TextureBinding &Target, FColor32 Color )
{
	if ( !CurrentCommands || !Target.TargetHeap )
	{
		return false;
	}
	const D3D12_CPU_DESCRIPTOR_HANDLE Rtv = Target.TargetHeap->GetCPUDescriptorHandleForHeapStart();
	const ERenderTargetColorFormat Format = Target.Format == EComputeTextureFormat::RGBA16F
		? ERenderTargetColorFormat::RGBA16F
		: ( Target.Format == EComputeTextureFormat::R32Float ? ERenderTargetColorFormat::R32Float : ERenderTargetColorFormat::RGBA8 );
	const float Values[4] = { Color.r / 255.0f, Color.g / 255.0f, Color.b / 255.0f, Color.a / 255.0f };
	const bool bMatchesInitial = Format == ERenderTargetColorFormat::RGBA8
		? ( Color.r == Target.InitialClearColor.r && Color.g == Target.InitialClearColor.g && Color.b == Target.InitialClearColor.b && Color.a == Target.InitialClearColor.a )
		: ( Values[0] == Target.InitialClearColorF.r && Values[1] == Target.InitialClearColorF.g && Values[2] == Target.InitialClearColorF.b && Values[3] == Target.InitialClearColorF.a );
	if ( bMatchesInitial )
	{
		CurrentCommands->ClearRenderTargetView( Rtv, Values, 0, nullptr );
		return true;
	}
	return ClearColorWithShader( Target.Width, Target.Height, Rtv, Color, Format );
}

bool CDX12RenderTargetPass::Begin( const FRenderTargetPassDesc &Desc )
{
	if ( Desc.bOverrideSceneExposure && !Desc.SceneExposure.IsValid() )
	{
		return false;
	}
	if ( Desc.bOverrideSceneBloom && !Desc.SceneBloom.IsValid() )
	{
		return false;
	}
	if ( bActive || bClosing || !bHealthy || !Device || !Textures || !Text || NextFenceValue >= TNumericLimits<uint64>::Max() - 1 || !NMath::IsFinite( Desc.Scale ) || Desc.Scale <= 0.0f || Desc.Scale > 16384.0f || ( Desc.bClearDepth && ( !NMath::IsFinite( Desc.ClearDepth ) || Desc.ClearDepth < 0.0f || Desc.ClearDepth > 1.0f ) ) )
	{
		return false;
	}
	TArray<FRenderTargetColorAttachment> RequestedColors; // 単一指定またはMRT指定の描画先群。
	if ( !Desc.ColorTargets.IsEmpty() )
	{
		if ( Desc.ColorTarget.IsValid() || !Desc.ColorTargets.GetData() || Desc.ColorTargets.Num() <= 0 || Desc.ColorTargets.Num() > static_cast<int32>( FRenderTargetPassDesc::MaxColorTargets ) )
		{
			return false;
		}
		for ( const FRenderTargetColorAttachment &Item : Desc.ColorTargets )
		{
			RequestedColors.Add( Item );
		}
	}
	else
	{
		if ( !Desc.ColorTarget.IsValid() )
		{
			return false;
		}
		RequestedColors.Add( FRenderTargetColorAttachment{ Desc.ColorTarget, Desc.ClearColor, Desc.bClearColor } );
	}
	TArray<FTextureResourceHandle> Handles; // ストア検証へ渡すハンドル配列。
	Handles.SetNum( RequestedColors.Num() );
	for ( int32 i = 0; i < RequestedColors.Num(); ++i )
	{
		Handles[i] = RequestedColors[i].Target;
	}
	if ( !EnsureSubmissionCapacity() )
	{
		return false;
	}
	TArray<FDX12TextureBinding> ColorBindings; // 検証済みの色描画先群。
	FDX12TextureBinding DepthBinding; // 検証済みの任意深度。
	if ( !Textures->BeginRenderTargetPass( TArrayView<const FTextureResourceHandle>( Handles.GetData(), Handles.Num() ), Desc.DepthTarget, ColorBindings, DepthBinding ) )
	{
		return false;
	}
	const int32 PassWidth = ColorBindings[0].Width;
	const int32 PassHeight = ColorBindings[0].Height;
	const bool bExternalDepth = Desc.DepthTarget.IsValid(); // 呼び出し側の読み取れる深度を使うか。
	if ( !bExternalDepth )
	{
		const float32 DesiredDepth = Desc.bClearDepth ? Desc.ClearDepth : 1.0f; // 内部深度の初期値。
		if ( !PrepareFallbackDepth( PassWidth, PassHeight, DesiredDepth ) )
		{
			Textures->EndRenderTargetPass();
			return false;
		}
		DepthBinding.Resource = FallbackDepth;
		DepthBinding.TargetHeap = FallbackDepthHeap;
		DepthBinding.Width = PassWidth;
		DepthBinding.Height = PassHeight;
		DepthBinding.InitialClearDepth = FallbackClearDepth;
	}
	Microsoft::WRL::ComPtr<ID3D12CommandAllocator> Allocator; // このパス専用の記録領域。
	Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> Commands; // このパス専用の命令列。
	if ( !AcquireRecording( Allocator, Commands ) )
	{
		Textures->EndRenderTargetPass();
		return false;
	}
	if ( !Renderer )
	{
		Renderer = new CDX12GameRenderer();
		if ( !Renderer->Initialize( Device.Get(), PassWidth, PassHeight, *Textures, *Text, DepthBinding.Resource.Get(), DepthBinding.TargetHeap.Get(), Buffers, Queue.Get(), Textures, GraphicsPipelines, UploadArena ) )
		{
			delete Renderer;
			Renderer = nullptr;
			Textures->EndRenderTargetPass();
			bHealthy = false;
			return false;
		}
	}
	else if ( !Renderer->BindTarget( PassWidth, PassHeight, DepthBinding.Resource.Get(), DepthBinding.TargetHeap.Get() ) )
	{
		Textures->EndRenderTargetPass();
		bHealthy = false;
		return false;
	}
	static const bool bRequestMeshletDepth = NCommandLine::HasFlag( "meshlet-hiz-culling" ) && !NCommandLine::HasFlag( "no-view-culling" ); // 固定モデルの試験経路も同じ深度を使う。
	FDX12HierarchicalDepthSnapshot Snapshot; // 生成に失敗しても通常の描画パスを開始できる。
	if ( ( Desc.bUseHierarchicalDepth || bRequestMeshletDepth ) && bExternalDepth && !Desc.bClearDepth && InitializedDepths.Contains( Desc.DepthTarget.Value ) )
	{
		uint64 Available = MaxHierarchicalDepthBytes; // GPU が使用中の階層の割当分を先に取り分ける。
		for ( const FSubmissionRecord &Record : Pending )
		{
			Available -= Record.HierarchicalDepth.AllocationBytes;
		}
		if ( ReusableHierarchicalDepth.Width == static_cast<uint32>( PassWidth ) && ReusableHierarchicalDepth.Height == static_cast<uint32>( PassHeight ) )
		{
			Snapshot = MoveTemp( ReusableHierarchicalDepth );
		}
		ReusableHierarchicalDepth = {};
		if ( !HierarchicalDepthBuilder.Record( Device.Get(), Commands.Get(), DepthBinding.Resource.Get(), Available, Snapshot ) )
		{
			Snapshot = {};
		}
	}
	TArray<D3D12_RESOURCE_BARRIER> Barriers; // 定常のSRV状態から描画書き込み状態へ遷移する。
	Barriers.SetNum( ColorBindings.Num() + ( bExternalDepth ? 1 : 0 ) );
	for ( int32 i = 0; i < ColorBindings.Num(); ++i )
	{
		Barriers[i] = {};
		Barriers[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		Barriers[i].Transition.pResource = ColorBindings[i].Resource.Get();
		Barriers[i].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		Barriers[i].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
		Barriers[i].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
	}
	if ( bExternalDepth )
	{
		D3D12_RESOURCE_BARRIER &DepthBarrier = Barriers[ColorBindings.Num()];
		DepthBarrier = {};
		DepthBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		DepthBarrier.Transition.pResource = DepthBinding.Resource.Get();
		DepthBarrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		DepthBarrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
		DepthBarrier.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
	}
	Commands->ResourceBarrier( static_cast<UINT>( Barriers.Num() ), Barriers.GetData() );
	CurrentAllocator = MoveTemp( Allocator );
	CurrentCommands = MoveTemp( Commands );
	TArray<D3D12_CPU_DESCRIPTOR_HANDLE> ColorRtvs;
	TArray<ERenderTargetColorFormat> ColorFormats;
	TArray<uint64> ForbiddenBindings;
	ColorRtvs.SetNum( ColorBindings.Num() );
	ColorFormats.SetNum( ColorBindings.Num() );
	for ( int32 i = 0; i < ColorBindings.Num(); ++i )
	{
		ColorRtvs[i] = ColorBindings[i].TargetHeap->GetCPUDescriptorHandleForHeapStart();
		ColorFormats[i] = ColorBindings[i].Format == EComputeTextureFormat::RGBA16F
			? ERenderTargetColorFormat::RGBA16F
			: ( ColorBindings[i].Format == EComputeTextureFormat::R32Float ? ERenderTargetColorFormat::R32Float : ERenderTargetColorFormat::RGBA8 );
		if ( ColorBindings[i].SrvGpuDescriptor != 0 )
		{
			ForbiddenBindings.Add( ColorBindings[i].SrvGpuDescriptor );
		}
	}
	if ( bExternalDepth && DepthBinding.SrvGpuDescriptor != 0 )
	{
		ForbiddenBindings.Add( DepthBinding.SrvGpuDescriptor );
	}
	const D3D12_CPU_DESCRIPTOR_HANDLE DepthDsv = DepthBinding.TargetHeap->GetCPUDescriptorHandleForHeapStart(); // 深度描画先のDSV。
	const bool bClearDepth = Desc.bClearDepth || ( !bExternalDepth && !bFallbackInitialized ); // 新規の内部深度はLoad要求でも一度初期化する。
	const float32 ClearDepthValue = Desc.bClearDepth ? Desc.ClearDepth : 1.0f; // 未提出で破棄した消去値に初回Loadを依存させない。
	const bool bFastDepthClear = bClearDepth && ClearDepthValue == DepthBinding.InitialClearDepth; // 作成時の最適化深度と一致する場合。
	if ( bClearDepth && !bFastDepthClear && !ClearDepthWithShader( PassWidth, PassHeight, DepthDsv, ClearDepthValue ) )
	{
		CurrentCommands.Reset();
		CurrentAllocator.Reset();
		Textures->EndRenderTargetPass();
		bHealthy = false;
		return false;
	}
	// 標準見た目では、RGBA8 の描画先 1 枚のパスも、主画面と同じく、3D を線形の光の HDR で描く（MRT・浮動小数点の描画先は、従来どおり）
	const bool bScenePass = Look == ERenderLook::Standard && ColorBindings.Num() == 1 && ColorFormats[0] == ERenderTargetColorFormat::RGBA8;
	Renderer->SetSceneLinearTarget( bScenePass ? ColorBindings[0].Resource.Get() : nullptr );
	Renderer->SetSceneBloom( bScenePass && Desc.bOverrideSceneBloom ? Desc.SceneBloom : Bloom );
	Renderer->SetSceneFxaaEnabled( bSceneFxaaEnabled );
	Renderer->SetGpuSegmentTimer( SegmentTimer );
	Renderer->SetSceneExposure( bScenePass && Desc.bOverrideSceneExposure ? Desc.SceneExposure : Exposure, ExposureSeconds, Handles[0].Value, Desc.ExposureViewId, ExposureFrame );
	if ( !Renderer->BeginFrame( CurrentCommands.Get(), TArrayView<const D3D12_CPU_DESCRIPTOR_HANDLE>( ColorRtvs.GetData(), ColorRtvs.Num() ), ImageHeap, Desc.Scale, bFastDepthClear, ClearDepthValue, TArrayView<const uint64>( ForbiddenBindings.GetData(), ForbiddenBindings.Num() ), TArrayView<const ERenderTargetColorFormat>( ColorFormats.GetData(), ColorFormats.Num() ) ) )
	{
		CurrentCommands.Reset();
		CurrentAllocator.Reset();
		Textures->EndRenderTargetPass();
		bHealthy = false;
		return false;
	}
	for ( int32 i = 0; i < ColorBindings.Num(); ++i )
	{
		if ( RequestedColors[i].bClear && !ClearColorAttachment( ColorBindings[i], RequestedColors[i].ClearColor ) )
		{
			Renderer->EndFrame();
			Renderer->AbortUploadTicket();
			CurrentCommands.Reset();
			CurrentAllocator.Reset();
			Textures->EndRenderTargetPass();
			bHealthy = false;
			return false;
		}
	}
	CurrentCommands->OMSetRenderTargets( static_cast<UINT>( ColorRtvs.Num() ), ColorRtvs.GetData(), FALSE, nullptr );
	ActiveColors = MoveTemp( ColorBindings );
	ActiveDepth = MoveTemp( DepthBinding );
	bUsingExternalDepth = bExternalDepth;
	bRecordClearFailed = false;
	ActiveTimestampBatchId = Timestamps ? Timestamps->BeginBatch() : 0;
	if ( Timestamps && ActiveTimestampBatchId == 0 )
	{
		Renderer->EndFrame();
		Renderer->AbortUploadTicket();
		CurrentCommands.Reset();
		CurrentAllocator.Reset();
		ActiveColors.Reset();
		ActiveDepth = FDX12TextureBinding();
		bUsingExternalDepth = false;
		Textures->EndRenderTargetPass();
		bHealthy = false;
		return false;
	}
	if ( SegmentTimer && SegmentTimer->IsEnabled() )
	{
		CDX12GpuSegmentTimer::FLabel Label; // ログに出す見出し（最初の色の描画先の寸法・枚数・深度の有無）。
		Label.Width = ActiveColors.Num() > 0 ? ActiveColors[0].Width : 0;
		Label.Height = ActiveColors.Num() > 0 ? ActiveColors[0].Height : 0;
		Label.NumColors = ActiveColors.Num();
		Label.bDepth = ActiveDepth.Resource != nullptr;
		SegmentTimer->OpenSegment( CDX12GpuSegmentTimer::ESegment::Pass, CurrentCommands.Get(), ActiveTimestampBatchId, Label );
	}
	ActiveDepthHandle = Desc.DepthTarget;
	bClearDepthOnBegin = Desc.bClearDepth;
	ActiveHierarchicalDepth = MoveTemp( Snapshot );
	Renderer->SetHierarchicalDepth( ActiveHierarchicalDepth.Buffer ? &ActiveHierarchicalDepth : nullptr );
	bActive = true;
	return true;
}

bool CDX12RenderTargetPass::End()
{
	if ( !bActive || bClosing || !bHealthy || !Renderer || !Textures || !CurrentCommands )
	{
		return false;
	}
	const bool bRendererEnded = Renderer->EndFrame(); // 最後の 3D の書き戻しも親区間に含める。
	if ( SegmentTimer )
	{
		SegmentTimer->CloseSegment( CDX12GpuSegmentTimer::ESegment::Pass, CurrentCommands.Get(), ActiveTimestampBatchId );
	}
	const bool bHasUnclosedTimestamps = Timestamps && ActiveTimestampBatchId != 0 && Timestamps->HasActiveRecording( ActiveTimestampBatchId );
	const bool bRendered = bRendererEnded && !bRecordClearFailed && !bHasUnclosedTimestamps; // 文字失敗・任意クリア失敗・自己参照競合・未閉鎖タイムスタンプがあれば提出しない。
	const uint64 UploadTicket = Renderer->TakeUploadTicket(); // 提出成否に応じて完了または破棄するアップロード予約。
	Textures->EndRenderTargetPass();
	bActive = false;
	bRecordClearFailed = false;
	FSubmissionRecord Created; // 完了まで保持する提出レコード。
	Created.HierarchicalDepth = MoveTemp( ActiveHierarchicalDepth );
	Renderer->MoveFrameResources( Created.Buffers, Created.Uploads, Created.Textures, Created.Pipelines );
	if ( !bRendered )
	{
		if ( UploadArena && UploadTicket != 0 )
		{
			UploadArena->AbortTicket( UploadTicket );
		}
		if ( Timestamps && ActiveTimestampBatchId != 0 )
		{
			Timestamps->AbortBatch( ActiveTimestampBatchId );
			ActiveTimestampBatchId = 0;
		}
		CurrentCommands->Close();
		CurrentCommands.Reset();
		CurrentAllocator.Reset();
		ActiveColors.Reset();
		ActiveDepth = FDX12TextureBinding();
		bUsingExternalDepth = false;
		return false;
	}
	TArray<D3D12_RESOURCE_BARRIER> Barriers; // パス終了時に後続の描画・compute読み取り用のSRV状態へ戻す。
	Barriers.SetNum( ActiveColors.Num() + ( bUsingExternalDepth ? 1 : 0 ) );
	for ( int32 i = 0; i < ActiveColors.Num(); ++i )
	{
		Barriers[i] = {};
		Barriers[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		Barriers[i].Transition.pResource = ActiveColors[i].Resource.Get();
		Barriers[i].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		Barriers[i].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
		Barriers[i].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	}
	if ( bUsingExternalDepth )
	{
		D3D12_RESOURCE_BARRIER &DepthBarrier = Barriers[ActiveColors.Num()];
		DepthBarrier = {};
		DepthBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		DepthBarrier.Transition.pResource = ActiveDepth.Resource.Get();
		DepthBarrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		DepthBarrier.Transition.StateBefore = D3D12_RESOURCE_STATE_DEPTH_WRITE;
		DepthBarrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	}
	CurrentCommands->ResourceBarrier( static_cast<UINT>( Barriers.Num() ), Barriers.GetData() );
	if ( FAILED( CurrentCommands->Close() ) )
	{
		if ( UploadArena && UploadTicket != 0 )
		{
			UploadArena->AbortTicket( UploadTicket );
		}
		if ( Timestamps && ActiveTimestampBatchId != 0 )
		{
			Timestamps->AbortBatch( ActiveTimestampBatchId );
			ActiveTimestampBatchId = 0;
		}
		CurrentCommands.Reset();
		CurrentAllocator.Reset();
		ActiveColors.Reset();
		ActiveDepth = FDX12TextureBinding();
		bUsingExternalDepth = false;
		bHealthy = false;
		return false;
	}
	Created.Allocator = MoveTemp( CurrentAllocator );
	Created.Commands = MoveTemp( CurrentCommands );
	Created.Colors = MoveTemp( ActiveColors );
	Created.Depth = MoveTemp( ActiveDepth );
	Created.Value = ++NextFenceValue;
	bUsingExternalDepth = false;
	Pending.Add( MoveTemp( Created ) );
	FSubmissionRecord &Submitted = Pending.Last(); // Signal失敗時もGPU完了まで保持する。
	ID3D12CommandList *Lists[] = { Submitted.Commands.Get() }; // 後続のSubmitComputeより先に同じDIRECTキューへ提出する。
	Queue->ExecuteCommandLists( 1, Lists );
	if ( ActiveDepthHandle.IsValid() && ( bClearDepthOnBegin || Renderer->DidClearDepth() ) && InitializedDepths.Num() < MaxTrackedDepths )
	{
		InitializedDepths.Add( ActiveDepthHandle.Value );
	}
	if ( Submitted.Depth.Resource.Get() == FallbackDepth.Get() )
	{
		// 記録失敗で破棄したパスは初期化済みにせず、実際の提出位置で更新する。
		bFallbackInitialized = true;
	}
	const uint64 BatchToCommit = ActiveTimestampBatchId;
	ActiveTimestampBatchId = 0;
	const bool bUploadCommitted = !UploadArena || UploadTicket == 0 || UploadArena->CommitTicket( UploadTicket );
	if ( !bUploadCommitted || ( BatchToCommit != 0 && !Timestamps->CommitBatch( BatchToCommit ) ) || FAILED( Queue->Signal( Fence.Get(), Submitted.Value ) ) )
	{
		bHealthy = false;
		return false;
	}
	return true;
}

bool CDX12RenderTargetPass::IsActive() const
{
	return bActive;
}

IRenderCanvas2D *CDX12RenderTargetPass::GetCanvas2D()
{
	return bActive && Renderer ? Renderer->GetCanvas2D() : nullptr;
}

IRenderGeometry3D *CDX12RenderTargetPass::GetGeometry3D()
{
	return bActive && Renderer ? Renderer->GetGeometry3D() : nullptr;
}

void CDX12RenderTargetPass::RecordClear( FColor32 Color )
{
	if ( !bActive || !Renderer || ActiveColors.IsEmpty() )
	{
		return;
	}
	Renderer->EndSceneSegment(); // 消去は描画先を直接塗るので、先に 3D の区間を書き戻す（あとの書き戻しで、消した色を上書きしない）
	TArray<D3D12_CPU_DESCRIPTOR_HANDLE> ColorRtvs;
	ColorRtvs.SetNum( ActiveColors.Num() );
	for ( int32 i = 0; i < ActiveColors.Num(); ++i )
	{
		ColorRtvs[i] = ActiveColors[i].TargetHeap->GetCPUDescriptorHandleForHeapStart();
		if ( !ClearColorAttachment( ActiveColors[i], Color ) )
		{
			bRecordClearFailed = true;
		}
	}
	if ( CurrentCommands )
	{
		CurrentCommands->OMSetRenderTargets( static_cast<UINT>( ColorRtvs.Num() ), ColorRtvs.GetData(), FALSE, nullptr );
	}
}

bool CDX12RenderTargetPass::WaitForGPU()
{
	if ( !bHealthy || !Device || !Completion.IsInitialized() || !Completion.Wait() )
	{
		return false;
	}
	CollectAfterGPUIdle();
	return true;
}

bool CDX12RenderTargetPass::BeginRenderTargetPass( const FRenderTargetPassDesc &Desc )
{
	return Begin( Desc );
}

bool CDX12RenderTargetPass::CopyColorRegion( int32 X0, int32 Y0, int32 X1, int32 Y1, const FDX12TextureBinding &Dest )
{
	if ( !bActive || !bHealthy || !CurrentCommands || !Renderer || ActiveColors.IsEmpty() || !ActiveColors[0].Resource || !Dest.Resource )
	{
		return false;
	}
	Renderer->EndSceneSegment(); // 3D の区間の絵を、写す前に描画先へ書き戻す
	return NDX12TextureCopy::RecordRegionCopy( CurrentCommands.Get(), ActiveColors[0].Resource.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, Dest.Resource.Get(), X0, Y0, X1, Y1 ) && Renderer->PinTexture( Dest );
}

bool CDX12RenderTargetPass::EndRenderTargetPass()
{
	return End();
}

bool CDX12RenderTargetPass::BeginGpuTimestamp( FGpuTimestampHandle Query )
{
	return bActive && bHealthy && CurrentCommands && Timestamps && ActiveTimestampBatchId != 0 && Timestamps->BeginRecording( CurrentCommands.Get(), ActiveTimestampBatchId, Query );
}

bool CDX12RenderTargetPass::EndGpuTimestamp( FGpuTimestampHandle Query )
{
	return bActive && bHealthy && CurrentCommands && Timestamps && ActiveTimestampBatchId != 0 && Timestamps->EndRecording( CurrentCommands.Get(), ActiveTimestampBatchId, Query );
}

void CDX12RenderTargetPass::SetSceneExposure( const FSceneExposure &InExposure, float32 DeltaSeconds )
{
	Exposure = InExposure;
	ExposureSeconds = DeltaSeconds;
	++ExposureFrame;
}
