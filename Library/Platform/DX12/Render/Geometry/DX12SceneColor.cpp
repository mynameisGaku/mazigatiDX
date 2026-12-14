// SPDX-License-Identifier: MIT
#include "MazigatiEngineShaderSources.generated.h"
#include "DX12SceneColor.h"

#include "Library/Core/Log/Log.h"
#include "Library/Platform/DX12/Pipeline/Geometry/DX12GeometryPipelineStore.h"
#include "Library/Platform/DX12/Resource/Timestamp/DX12GpuSegmentTimer.h"
#include "Library/Math/MathUtils.h"

DEFINE_LOG_CATEGORY_STATIC( LogDX12SceneColor, Log )

namespace
{
	// 測る画像の大きさ（HDR の画像を、この数のブロックに分けて、ブロックごとに輝度の対数を足す）
	constexpr int32 MeasureSize = 16;
}

bool CDX12SceneColor::Initialize( ID3D12Device *InDevice )
{
	if ( Device || !InDevice )
	{
		return false;
	}
	const auto &Source = NEngineShaderSources::DX12_SceneColor;
	Microsoft::WRL::ComPtr<ID3DBlob> Vertex;
	Microsoft::WRL::ComPtr<ID3DBlob> PromotePixel;
	Microsoft::WRL::ComPtr<ID3DBlob> ResolvePixel;
	Microsoft::WRL::ComPtr<ID3DBlob> MeasurePixel;
	Microsoft::WRL::ComPtr<ID3DBlob> ReducePixel;
	Microsoft::WRL::ComPtr<ID3DBlob> AdaptPixel;
	Microsoft::WRL::ComPtr<ID3DBlob> BloomBrightPixel;
	Microsoft::WRL::ComPtr<ID3DBlob> BloomDownPixel;
	Microsoft::WRL::ComPtr<ID3DBlob> BloomUpPixel;
	if ( FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "VS", "vs_5_0", 0, 0, &Vertex, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "PromotePS", "ps_5_0", 0, 0, &PromotePixel, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "ResolvePS", "ps_5_0", 0, 0, &ResolvePixel, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "MeasurePS", "ps_5_0", 0, 0, &MeasurePixel, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "ReducePS", "ps_5_0", 0, 0, &ReducePixel, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "AdaptPS", "ps_5_0", 0, 0, &AdaptPixel, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "BloomBrightPS", "ps_5_0", 0, 0, &BloomBrightPixel, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "BloomDownPS", "ps_5_0", 0, 0, &BloomDownPixel, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "BloomUpPS", "ps_5_0", 0, 0, &BloomUpPixel, nullptr ) ) )
	{
		return false;
	}
	D3D12_DESCRIPTOR_RANGE Range = {};
	Range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	Range.NumDescriptors = 2;
	D3D12_DESCRIPTOR_RANGE ExposureRange = {};
	ExposureRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	ExposureRange.NumDescriptors = 1;
	ExposureRange.BaseShaderRegister = 2;
	D3D12_DESCRIPTOR_RANGE BloomRange = {};
	BloomRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	BloomRange.NumDescriptors = 1;
	BloomRange.BaseShaderRegister = 3;
	D3D12_ROOT_PARAMETER Parameters[4] = {};
	Parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t0・t1
	Parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	Parameters[0].DescriptorTable.NumDescriptorRanges = 1;
	Parameters[0].DescriptorTable.pDescriptorRanges = &Range;
	Parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; // b0: 露出・自動露出・bloom の値 12 個
	Parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	Parameters[1].Constants.ShaderRegister = 0;
	Parameters[1].Constants.Num32BitValues = 12;
	Parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t2: 自動露出の、いまの露出
	Parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	Parameters[2].DescriptorTable.NumDescriptorRanges = 1;
	Parameters[2].DescriptorTable.pDescriptorRanges = &ExposureRange;
	Parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t3: bloom の段 0
	Parameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	Parameters[3].DescriptorTable.NumDescriptorRanges = 1;
	Parameters[3].DescriptorTable.pDescriptorRanges = &BloomRange;
	// FXAA が表示色を双一次補間で読み、画面の反対側を参照しないための固定サンプラー。
	D3D12_STATIC_SAMPLER_DESC LinearClamp = {};
	LinearClamp.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
	LinearClamp.AddressU = LinearClamp.AddressV = LinearClamp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	LinearClamp.MaxAnisotropy = 1;
	LinearClamp.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	LinearClamp.MaxLOD = D3D12_FLOAT32_MAX;
	LinearClamp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	D3D12_ROOT_SIGNATURE_DESC RootDesc = {};
	RootDesc.NumParameters = 4;
	RootDesc.pParameters = Parameters;
	RootDesc.NumStaticSamplers = 1;
	RootDesc.pStaticSamplers = &LinearClamp;
	Microsoft::WRL::ComPtr<ID3DBlob> Serialized;
	if ( FAILED( D3D12SerializeRootSignature( &RootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &Serialized, nullptr ) ) || FAILED( InDevice->CreateRootSignature( 0, Serialized->GetBufferPointer(), Serialized->GetBufferSize(), IID_PPV_ARGS( &RootSignature ) ) ) )
	{
		return false;
	}
	const auto MakePipeline = [&]( ID3DBlob *Pixel, DXGI_FORMAT Format, Microsoft::WRL::ComPtr<ID3D12PipelineState> &Out, bool bAdditive = false )
	{
		return CreatePipeline( InDevice, Vertex.Get(), Pixel, Format, Out, bAdditive );
	};
	if ( !MakePipeline( PromotePixel.Get(), CDX12GeometryPipelineStore::SceneLinearFormat, PromotePipeline ) || !MakePipeline( ResolvePixel.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, ResolvePipeline )
		|| !MakePipeline( MeasurePixel.Get(), DXGI_FORMAT_R32G32_FLOAT, MeasurePipeline ) || !MakePipeline( ReducePixel.Get(), DXGI_FORMAT_R32G32_FLOAT, ReducePipeline )
		|| !MakePipeline( AdaptPixel.Get(), DXGI_FORMAT_R32_FLOAT, AdaptPipeline )
		|| !MakePipeline( BloomBrightPixel.Get(), CDX12GeometryPipelineStore::SceneLinearFormat, BloomBrightPipeline ) || !MakePipeline( BloomDownPixel.Get(), CDX12GeometryPipelineStore::SceneLinearFormat, BloomDownPipeline )
		|| !MakePipeline( BloomUpPixel.Get(), CDX12GeometryPipelineStore::SceneLinearFormat, BloomUpPipeline, true ) )
	{
		return false;
	}
	D3D12_DESCRIPTOR_HEAP_DESC RtvDesc = {};
	RtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	RtvDesc.NumDescriptors = MaxSizes + NumExposureTextures + MaxSizes * BloomLevels + MaxSizes;
	D3D12_DESCRIPTOR_HEAP_DESC SrvDesc = {};
	SrvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	// bloom の最後の段と FXAA の表の間に、bloom 用の空の記述子を1つ置く。
	SrvDesc.NumDescriptors = GetHistogramUavIndex() + 3; // 集計結果の書き込み用 1 枠と、画素側の t0・t1 用の 2 枠。
	SrvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	if ( FAILED( InDevice->CreateDescriptorHeap( &RtvDesc, IID_PPV_ARGS( &RtvHeap ) ) ) || FAILED( InDevice->CreateDescriptorHeap( &SrvDesc, IID_PPV_ARGS( &SrvHeap ) ) ) )
	{
		return false;
	}
	RtvStride = InDevice->GetDescriptorHandleIncrementSize( D3D12_DESCRIPTOR_HEAP_TYPE_RTV );
	SrvStride = InDevice->GetDescriptorHandleIncrementSize( D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV );
	Device = InDevice;
	// すべての SRV の置き場を、空の画像で埋める（まだ作っていない画像を指す表も、有効な記述子だけを指す）
	{
		D3D12_SHADER_RESOURCE_VIEW_DESC Empty = {};
		Empty.Format = CDX12GeometryPipelineStore::SceneLinearFormat;
		Empty.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		Empty.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		Empty.Texture2D.MipLevels = 1;
		D3D12_CPU_DESCRIPTOR_HANDLE Slot = SrvHeap->GetCPUDescriptorHandleForHeapStart();
		for ( uint32 Index = 0; Index < SrvDesc.NumDescriptors; ++Index )
		{
			InDevice->CreateShaderResourceView( nullptr, &Empty, Slot );
			Slot.ptr += SrvStride;
		}
	}
	if ( !CreateExposureTextures() )
	{
		ResetAfterGPUIdle();
		return false;
	}
	PendingFxaaVertex = MoveTemp( Vertex ); // 初回に有効になったときだけ追加のパイプラインを作る。
	return true;
}

bool CDX12SceneColor::CreatePipeline( ID3D12Device *PipelineDevice, ID3DBlob *Vertex, ID3DBlob *Pixel, DXGI_FORMAT Format, Microsoft::WRL::ComPtr<ID3D12PipelineState> &Out, bool bAdditive ) const
{
	D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {}; // 全画面の三角形を色の描画先1枚に描く。
	Desc.pRootSignature = RootSignature.Get();
	Desc.VS = { Vertex->GetBufferPointer(), Vertex->GetBufferSize() };
	Desc.PS = { Pixel->GetBufferPointer(), Pixel->GetBufferSize() };
	Desc.SampleMask = UINT_MAX;
	Desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	Desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	Desc.RasterizerState.DepthClipEnable = TRUE;
	Desc.RTVFormats[0] = Format;
	Desc.NumRenderTargets = 1;
	Desc.SampleDesc.Count = 1;

	D3D12_RENDER_TARGET_BLEND_DESC &Blend = Desc.BlendState.RenderTarget[0]; // bloom の拡大だけを加算する。
	Blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	if ( bAdditive )
	{
		Blend.BlendEnable = TRUE;
		Blend.SrcBlend = D3D12_BLEND_ONE;
		Blend.DestBlend = D3D12_BLEND_ONE;
		Blend.BlendOp = D3D12_BLEND_OP_ADD;
		Blend.SrcBlendAlpha = D3D12_BLEND_ONE;
		Blend.DestBlendAlpha = D3D12_BLEND_ONE;
		Blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	}
	return SUCCEEDED( PipelineDevice->CreateGraphicsPipelineState( &Desc, IID_PPV_ARGS( &Out ) ) );
}

bool CDX12SceneColor::EnsureFxaaPipeline()
{
	if ( FxaaPipeline )
	{
		return true;
	}
	if ( !PendingFxaaVertex )
	{
		return false;
	}
	// 頂点のバイトコードを受け取って準備を試す。失敗した場合は再作成まで試行しない。
	const Microsoft::WRL::ComPtr<ID3DBlob> Vertex = MoveTemp( PendingFxaaVertex );
	const auto &Source = NEngineShaderSources::DX12_Fxaa; // サンプルと同じ輪郭補正のソース。
	const D3D_SHADER_MACRO Defines[] = { { "FXAA_SCENE_SEGMENT", "1" }, { nullptr, nullptr } }; // 3D 区間用の入口を選ぶ。
	Microsoft::WRL::ComPtr<ID3DBlob> Pixel; // 3D 区間用の画素シェーダー。
	Microsoft::WRL::ComPtr<ID3DBlob> Diagnostics; // 失敗時にコンパイラが返した理由。
	if ( FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Fxaa.hlsl", Defines, nullptr, "SceneFxaaPS", "ps_5_0", 0, 0, &Pixel, &Diagnostics ) ) || !CreatePipeline( Device.Get(), Vertex.Get(), Pixel.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, FxaaPipeline ) )
	{
		LOG( LogDX12SceneColor, Warning, "Scene FXAA unavailable: %s", Diagnostics ? static_cast<const char*>( Diagnostics->GetBufferPointer() ) : "pipeline creation failed" );
		return false;
	}
	return true;
}

bool CDX12SceneColor::CreateExposureTextures( int32 First, int32 End )
{
	// 最初の 2 枚は測光用。以降は必要になった視点の分だけ画像を確保し、記述子を作り直さない。
	D3D12_HEAP_PROPERTIES Heap = {};
	Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	for ( int32 Index = First; Index < End; ++Index )
	{
		if ( ExposureTextures[Index] )
		{
			continue;
		}
		const int32 Size = Index == 0 ? MeasureSize : 1; // 集計結果と履歴は各 1 画素。
		D3D12_RESOURCE_DESC Desc = {};
		Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		Desc.Width = static_cast<UINT64>( Size );
		Desc.Height = static_cast<UINT>( Size );
		Desc.DepthOrArraySize = 1;
		Desc.MipLevels = 1;
		Desc.SampleDesc.Count = 1;
		Desc.Format = Index < 2 ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R32_FLOAT;
		Desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
		D3D12_CLEAR_VALUE Clear = {};
		Clear.Format = Desc.Format;
		if ( FAILED( Device->CreateCommittedResource( &Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &Clear, IID_PPV_ARGS( &ExposureTextures[Index] ) ) ) )
		{
			return false;
		}
		ExposureStates[Index] = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		Device->CreateRenderTargetView( ExposureTextures[Index].Get(), nullptr, GetExposureRtv( Index ) );
		D3D12_SHADER_RESOURCE_VIEW_DESC View = {};
		View.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		View.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		View.Texture2D.MipLevels = 1;
		View.Format = Desc.Format;
		D3D12_CPU_DESCRIPTOR_HANDLE Slot = SrvHeap->GetCPUDescriptorHandleForHeapStart();
		Slot.ptr += static_cast<SIZE_T>( 3 * MaxSizes + Index ) * SrvStride;
		Device->CreateShaderResourceView( ExposureTextures[Index].Get(), &View, Slot );
	}
	return true;
}

void CDX12SceneColor::SetExposureView( uint64 TargetId, uint32 ViewId, uint64 FrameId )
{
	ExposureTargetId = TargetId;
	ExposureViewId = ViewId;
	ExposureFrameId = FrameId;
}

bool CDX12SceneColor::SelectExposureHistory( bool bAuto, float32& InOutSeconds )
{
	if ( !bAuto && ExposureUse == 0 )
	{
		return false;
	}
	int32 Oldest = 0; // 空きを優先し、満杯なら最後に使った順で選ぶ。
	for ( int32 Index = 0; Index < MaxExposureViews; ++Index )
	{
		FExposureHistory& History = Histories[Index]; // 描画先が同じでも別のカメラには渡さない。
		if ( History.LastUse && History.TargetId == ExposureTargetId && History.ViewId == ExposureViewId )
		{
			if ( !bAuto )
			{
				History = {}; // 固定から自動に戻したときは現在の明るさから始める。
				return false;
			}
			if ( ExposureFrameId && History.Frame == ExposureFrameId )
			{
				InOutSeconds = 0.0f;
			}
			ExposureSlot = Index;
			CurrentExposure = History.Texture;
			bExposureHistory = true;
			return true;
		}
		if ( History.LastUse < Histories[Oldest].LastUse )
		{
			Oldest = Index;
		}
	}
	if ( !bAuto )
	{
		return false;
	}
	const int32 First = 2 + 2 * Oldest; // 測光用 2 枚の後ろに履歴を置く。
	if ( !ExposureTextures[First + 1] && !CreateExposureTextures( First, First + 2 ) )
	{
		return false; // 画像を用意できない視点は固定露出で描く。
	}
	ExposureSlot = Oldest;
	CurrentExposure = First;
	bExposureHistory = false;
	return true;
}

D3D12_CPU_DESCRIPTOR_HANDLE CDX12SceneColor::GetExposureRtv( int32 Index ) const
{
	D3D12_CPU_DESCRIPTOR_HANDLE Rtv = RtvHeap->GetCPUDescriptorHandleForHeapStart();
	Rtv.ptr += static_cast<SIZE_T>( MaxSizes + Index ) * RtvStride;
	return Rtv;
}

bool CDX12SceneColor::Select( int32 InWidth, int32 InHeight )
{
	if ( !Device || InWidth <= 0 || InHeight <= 0 )
	{
		return false;
	}
	int32 Empty = -1;
	for ( int32 Index = 0; Index < MaxSizes; ++Index )
	{
		if ( Sets[Index].Hdr && Sets[Index].Width == InWidth && Sets[Index].Height == InHeight )
		{
			Selected = Index;
			return true;
		}
		if ( !Sets[Index].Hdr && Empty < 0 )
		{
			Empty = Index;
		}
	}
	if ( Empty < 0 || !CreateSized( Empty, InWidth, InHeight ) )
	{
		return false; // 組が埋まっている（使用中かもしれない記述子は書き直さない）か、作れない
	}
	Selected = Empty;
	return true;
}

bool CDX12SceneColor::CreateSized( int32 Index, int32 InWidth, int32 InHeight )
{
	D3D12_HEAP_PROPERTIES Heap = {};
	Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC Desc = {};
	Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	Desc.Width = static_cast<UINT64>( InWidth );
	Desc.Height = static_cast<UINT>( InHeight );
	Desc.DepthOrArraySize = 1;
	Desc.MipLevels = 1;
	Desc.SampleDesc.Count = 1;
	Desc.Format = CDX12GeometryPipelineStore::SceneLinearFormat;
	Desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
	D3D12_CLEAR_VALUE Clear = {};
	Clear.Format = Desc.Format;
	Microsoft::WRL::ComPtr<ID3D12Resource> NewHdr;
	if ( FAILED( Device->CreateCommittedResource( &Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_RENDER_TARGET, &Clear, IID_PPV_ARGS( &NewHdr ) ) ) )
	{
		return false;
	}
	Desc.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS; // sRGB としても、そのままの値としても読む
	Desc.Flags = D3D12_RESOURCE_FLAG_NONE;
	Microsoft::WRL::ComPtr<ID3D12Resource> NewBefore;
	if ( FAILED( Device->CreateCommittedResource( &Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS( &NewBefore ) ) ) )
	{
		return false;
	}
	D3D12_CPU_DESCRIPTOR_HANDLE Rtv = RtvHeap->GetCPUDescriptorHandleForHeapStart();
	Rtv.ptr += static_cast<SIZE_T>( Index ) * RtvStride;
	Device->CreateRenderTargetView( NewHdr.Get(), nullptr, Rtv );
	D3D12_SHADER_RESOURCE_VIEW_DESC View = {};
	View.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	View.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	View.Texture2D.MipLevels = 1;
	D3D12_CPU_DESCRIPTOR_HANDLE Slot = SrvHeap->GetCPUDescriptorHandleForHeapStart();
	Slot.ptr += static_cast<SIZE_T>( 3 * Index ) * SrvStride;
	View.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; // [0] 写し: ハードウェアが sRGB を線形の光へ直して読む
	Device->CreateShaderResourceView( NewBefore.Get(), &View, Slot );
	Slot.ptr += SrvStride;
	View.Format = CDX12GeometryPipelineStore::SceneLinearFormat; // [1] HDR
	Device->CreateShaderResourceView( NewHdr.Get(), &View, Slot );
	Slot.ptr += SrvStride;
	View.Format = DXGI_FORMAT_R8G8B8A8_UNORM; // [2] 写し（アルファ）
	Device->CreateShaderResourceView( NewBefore.Get(), &View, Slot );
	FSized &Set = Sets[Index];
	Set.Width = InWidth;
	Set.Height = InHeight;
	Set.Hdr = NewHdr;
	Set.Before = NewBefore;
	Set.HdrState = D3D12_RESOURCE_STATE_RENDER_TARGET;
	Set.BeforeState = D3D12_RESOURCE_STATE_COPY_DEST;
	return true;
}

void CDX12SceneColor::Transition( ID3D12GraphicsCommandList *Commands, ID3D12Resource *Resource, D3D12_RESOURCE_STATES &State, D3D12_RESOURCE_STATES Next )
{
	if ( State == Next )
	{
		return;
	}
	D3D12_RESOURCE_BARRIER Barrier = {};
	Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	Barrier.Transition.pResource = Resource;
	Barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	Barrier.Transition.StateBefore = State;
	Barrier.Transition.StateAfter = Next;
	Commands->ResourceBarrier( 1, &Barrier );
	State = Next;
}

int32 CDX12SceneColor::GetBloomSrvIndex( int32 Set, int32 Level )
{
	return 3 * MaxSizes + NumExposureTextures + Set * BloomLevels + Level;
}

D3D12_CPU_DESCRIPTOR_HANDLE CDX12SceneColor::GetBloomRtv( int32 Set, int32 Level ) const
{
	D3D12_CPU_DESCRIPTOR_HANDLE Rtv = RtvHeap->GetCPUDescriptorHandleForHeapStart();
	Rtv.ptr += static_cast<SIZE_T>( MaxSizes + NumExposureTextures + Set * BloomLevels + Level ) * RtvStride;
	return Rtv;
}

bool CDX12SceneColor::EnsureBloom( int32 Index )
{
	FSized &Set = Sets[Index];
	if ( Set.bBloomReady )
	{
		return true;
	}
	if ( Set.bBloomFailed || !Set.Hdr )
	{
		return false;
	}
	D3D12_HEAP_PROPERTIES Heap = {};
	Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	Microsoft::WRL::ComPtr<ID3D12Resource> Made[BloomLevels];
	int32 Width = Set.Width, Height = Set.Height;
	for ( int32 Level = 0; Level < BloomLevels; ++Level )
	{
		Width = NMath::Max( 1, ( Width + 1 ) / 2 ); // 半分の大きさ（切り上げ）から、さらに半分へ
		Height = NMath::Max( 1, ( Height + 1 ) / 2 );
		D3D12_RESOURCE_DESC Desc = {};
		Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		Desc.Width = static_cast<UINT64>( Width );
		Desc.Height = static_cast<UINT>( Height );
		Desc.DepthOrArraySize = 1;
		Desc.MipLevels = 1;
		Desc.SampleDesc.Count = 1;
		Desc.Format = CDX12GeometryPipelineStore::SceneLinearFormat;
		Desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
		D3D12_CLEAR_VALUE Clear = {};
		Clear.Format = Desc.Format;
		if ( FAILED( Device->CreateCommittedResource( &Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &Clear, IID_PPV_ARGS( &Made[Level] ) ) ) )
		{
			Set.bBloomFailed = true;
			return false;
		}
		Set.BloomWidth[Level] = Width;
		Set.BloomHeight[Level] = Height;
	}
	for ( int32 Level = 0; Level < BloomLevels; ++Level )
	{
		Set.Bloom[Level] = Made[Level];
		Set.BloomState[Level] = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		Device->CreateRenderTargetView( Set.Bloom[Level].Get(), nullptr, GetBloomRtv( Index, Level ) );
		D3D12_SHADER_RESOURCE_VIEW_DESC View = {};
		View.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		View.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		View.Texture2D.MipLevels = 1;
		View.Format = CDX12GeometryPipelineStore::SceneLinearFormat;
		D3D12_CPU_DESCRIPTOR_HANDLE Slot = SrvHeap->GetCPUDescriptorHandleForHeapStart();
		Slot.ptr += static_cast<SIZE_T>( GetBloomSrvIndex( Index, Level ) ) * SrvStride;
		Device->CreateShaderResourceView( Set.Bloom[Level].Get(), &View, Slot );
	}
	Set.bBloomReady = true;
	return true;
}

int32 CDX12SceneColor::GetFxaaSrvIndex( int32 Index )
{
	return 3 * MaxSizes + NumExposureTextures + MaxSizes * BloomLevels + 1 + 2 * Index;
}

D3D12_CPU_DESCRIPTOR_HANDLE CDX12SceneColor::GetFxaaRtv( int32 Index ) const
{
	D3D12_CPU_DESCRIPTOR_HANDLE Rtv = RtvHeap->GetCPUDescriptorHandleForHeapStart();
	Rtv.ptr += static_cast<SIZE_T>( MaxSizes + NumExposureTextures + MaxSizes * BloomLevels + Index ) * RtvStride;
	return Rtv;
}

bool CDX12SceneColor::EnsureFxaaInput( int32 Index )
{
	FSized &Set = Sets[Index]; // この寸法の FXAA 用画像を、後続のフレームでも再利用する。
	if ( Set.FxaaInput )
	{
		return true;
	}
	if ( Set.bFxaaInputFailed )
	{
		return false;
	}
	D3D12_HEAP_PROPERTIES Heap = {}; // GPU が表示色を書き込み、直後にシェーダーから読む。
	Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC Desc = Set.Hdr->GetDesc(); // HDR と同じ寸法で、表示済みの値を RGBA8 に保存する。
	Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	if ( FAILED( Device->CreateCommittedResource( &Heap, D3D12_HEAP_FLAG_NONE, &Desc, Set.FxaaInputState, nullptr, IID_PPV_ARGS( &Set.FxaaInput ) ) ) )
	{
		Set.bFxaaInputFailed = true;
		LOG( LogDX12SceneColor, Warning, "Scene FXAA: cannot allocate the %dx%d input image", Set.Width, Set.Height );
		return false;
	}
	Device->CreateRenderTargetView( Set.FxaaInput.Get(), nullptr, GetFxaaRtv( Index ) );
	D3D12_SHADER_RESOURCE_VIEW_DESC View = {}; // 表示色を sRGB から変換せずに読み取る。
	View.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	View.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	View.Texture2D.MipLevels = 1;
	View.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	D3D12_CPU_DESCRIPTOR_HANDLE Slot = SrvHeap->GetCPUDescriptorHandleForHeapStart(); // t0 の表示色と t1 の HDR の範囲。
	Slot.ptr += static_cast<SIZE_T>( GetFxaaSrvIndex( Index ) ) * SrvStride;
	Device->CreateShaderResourceView( Set.FxaaInput.Get(), &View, Slot );
	Slot.ptr += SrvStride;
	View.Format = CDX12GeometryPipelineStore::SceneLinearFormat;
	Device->CreateShaderResourceView( Set.Hdr.Get(), &View, Slot );
	return true;
}

void CDX12SceneColor::RunBloom( ID3D12GraphicsCommandList *Commands, const float32 ( &Values )[12] )
{
	FSized &Set = Sets[Selected];
	// 段 0: しきい値を超える光を、半分の大きさへ
	Transition( Commands, Set.Bloom[0].Get(), Set.BloomState[0], D3D12_RESOURCE_STATE_RENDER_TARGET );
	DrawPass( Commands, BloomBrightPipeline.Get(), GetBloomRtv( Selected, 0 ), Set.BloomWidth[0], Set.BloomHeight[0], 3 * Selected + 1, Values );
	Transition( Commands, Set.Bloom[0].Get(), Set.BloomState[0], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	// 縮める
	for ( int32 Level = 1; Level < BloomLevels; ++Level )
	{
		Transition( Commands, Set.Bloom[Level].Get(), Set.BloomState[Level], D3D12_RESOURCE_STATE_RENDER_TARGET );
		DrawPass( Commands, BloomDownPipeline.Get(), GetBloomRtv( Selected, Level ), Set.BloomWidth[Level], Set.BloomHeight[Level], GetBloomSrvIndex( Selected, Level - 1 ), Values );
		Transition( Commands, Set.Bloom[Level].Get(), Set.BloomState[Level], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	}
	// 足し戻して広げる（一番小さい段から、1 つ上の段へ。上の段は、縮めた画像の上に、加算で足す）
	for ( int32 Level = BloomLevels - 2; Level >= 0; --Level )
	{
		Transition( Commands, Set.Bloom[Level].Get(), Set.BloomState[Level], D3D12_RESOURCE_STATE_RENDER_TARGET );
		DrawPass( Commands, BloomUpPipeline.Get(), GetBloomRtv( Selected, Level ), Set.BloomWidth[Level], Set.BloomHeight[Level], GetBloomSrvIndex( Selected, Level + 1 ), Values );
		Transition( Commands, Set.Bloom[Level].Get(), Set.BloomState[Level], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	}
}

void CDX12SceneColor::DrawPass( ID3D12GraphicsCommandList *Commands, ID3D12PipelineState *Pipeline, D3D12_CPU_DESCRIPTOR_HANDLE Target, int32 Width, int32 Height, int32 Table, const float32 ( &InValues )[12] )
{
	float32 Values[12];
	FMemory::Memcpy( Values, InValues, sizeof( Values ) );
	Values[10] = static_cast<float32>( Width ); // この描画先の大きさ
	Values[11] = static_cast<float32>( Height );
	const D3D12_VIEWPORT Viewport = { 0.0f, 0.0f, static_cast<float32>( Width ), static_cast<float32>( Height ), 0.0f, 1.0f };
	const D3D12_RECT Scissor = { 0, 0, static_cast<LONG>( Width ), static_cast<LONG>( Height ) };
	Commands->OMSetRenderTargets( 1, &Target, FALSE, nullptr );
	Commands->RSSetViewports( 1, &Viewport );
	Commands->RSSetScissorRects( 1, &Scissor );
	ID3D12DescriptorHeap *Heaps[] = { SrvHeap.Get() };
	Commands->SetDescriptorHeaps( 1, Heaps );
	Commands->SetGraphicsRootSignature( RootSignature.Get() );
	const D3D12_GPU_DESCRIPTOR_HANDLE Start = SrvHeap->GetGPUDescriptorHandleForHeapStart();
	D3D12_GPU_DESCRIPTOR_HANDLE TableHandle = Start;
	TableHandle.ptr += static_cast<UINT64>( Table ) * SrvStride;
	D3D12_GPU_DESCRIPTOR_HANDLE ExposureHandle = Start; // t2 = いまの露出（自動露出でないときも、有効な画像を置く）
	ExposureHandle.ptr += static_cast<UINT64>( 3 * MaxSizes + CurrentExposure ) * SrvStride;
	Commands->SetGraphicsRootDescriptorTable( 0, TableHandle );
	D3D12_GPU_DESCRIPTOR_HANDLE BloomHandle = Start; // t3 = 選んだ組の bloom の段 0（作っていないときは、空の記述子）
	BloomHandle.ptr += static_cast<UINT64>( GetBloomSrvIndex( Selected >= 0 ? Selected : 0, 0 ) ) * SrvStride;
	Commands->SetGraphicsRoot32BitConstants( 1, 12, Values, 0 );
	Commands->SetGraphicsRootDescriptorTable( 2, ExposureHandle );
	Commands->SetGraphicsRootDescriptorTable( 3, BloomHandle );
	Commands->SetPipelineState( Pipeline );
	Commands->IASetPrimitiveTopology( D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
	Commands->DrawInstanced( 3, 1, 0, 0 );
}

bool CDX12SceneColor::Promote( ID3D12GraphicsCommandList *Commands, ID3D12Resource *Color )
{
	if ( !Commands || !Color || Selected < 0 || !Sets[Selected].Hdr )
	{
		return false;
	}
	FSized &Set = Sets[Selected];
	// 描画先を写す（区間の前の色とアルファ）
	D3D12_RESOURCE_STATES ColorState = D3D12_RESOURCE_STATE_RENDER_TARGET;
	Transition( Commands, Color, ColorState, D3D12_RESOURCE_STATE_COPY_SOURCE );
	Transition( Commands, Set.Before.Get(), Set.BeforeState, D3D12_RESOURCE_STATE_COPY_DEST );
	Commands->CopyResource( Set.Before.Get(), Color );
	Transition( Commands, Color, ColorState, D3D12_RESOURCE_STATE_RENDER_TARGET );
	Transition( Commands, Set.Before.Get(), Set.BeforeState, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	// 線形の光へ直して、HDR の画像へ（アルファは 0）
	Transition( Commands, Set.Hdr.Get(), Set.HdrState, D3D12_RESOURCE_STATE_RENDER_TARGET );
	const float32 Values[12] = { 1.0f };
	DrawPass( Commands, PromotePipeline.Get(), GetRtv(), Set.Width, Set.Height, 3 * Selected, Values );
	return true;
}

int32 CDX12SceneColor::GetHistogramUavIndex() const
{
	return GetFxaaSrvIndex( 0 ) + 2 * MaxSizes;
}

bool CDX12SceneColor::MeasureHistogram( ID3D12GraphicsCommandList* Commands, const FSceneExposure& Exposure )
{
	D3D12_CPU_DESCRIPTOR_HANDLE Write = SrvHeap->GetCPUDescriptorHandleForHeapStart(); // 計算結果を 1 画素に書く。
	Write.ptr += static_cast<SIZE_T>( GetHistogramUavIndex() ) * SrvStride;
	D3D12_CPU_DESCRIPTOR_HANDLE Read = Write; // 直後の表から順応処理が同じ画素を読む。
	Read.ptr += SrvStride;
	if ( !Histogram.Prepare( Device.Get(), Write, Read ) )
	{
		return false;
	}
	D3D12_GPU_DESCRIPTOR_HANDLE Input = SrvHeap->GetGPUDescriptorHandleForHeapStart(); // 表示中の HDR 画像。
	D3D12_GPU_DESCRIPTOR_HANDLE Output = Input; // 順応前の測光値。
	Input.ptr += static_cast<UINT64>( 3 * Selected + 1 ) * SrvStride;
	Output.ptr += static_cast<UINT64>( GetHistogramUavIndex() ) * SrvStride;
	FSized& Set = Sets[Selected]; // ブルームや書き戻しの前に画素用へ戻す。
	Transition( Commands, Set.Hdr.Get(), Set.HdrState, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE );
	Histogram.Measure( Commands, SrvHeap.Get(), Input, Output, Exposure );
	Transition( Commands, Set.Hdr.Get(), Set.HdrState, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	return true;
}

void CDX12SceneColor::Adapt( ID3D12GraphicsCommandList *Commands, const FSceneExposure &Exposure, float32 DeltaSeconds )
{
	const float32 Seconds = NMath::IsFinite( DeltaSeconds ) ? NMath::Clamp( DeltaSeconds, 0.0f, 1.0f ) : 0.0f;
	const float32 Rate = 1.0f - NMath::Exp( -Seconds * Exposure.AutoSpeed ); // この時間で、目標へ近づく割合（対数で）
	FExposureHistory& History = Histories[ExposureSlot]; // 同じフレームの後続パスは直前の結果をそのまま読む。
	const bool bCanAdaptUp = Exposure.AutoSpeedUp < 0.0f ? Rate > 0.0f : Exposure.AutoSpeedUp > 0.0f; // 明所に入ったとき。
	const bool bCanAdaptDown = Exposure.AutoSpeedDown < 0.0f ? Rate > 0.0f : Exposure.AutoSpeedDown > 0.0f; // 暗所に入ったとき。
	if ( bExposureHistory && ( Seconds == 0.0f || ( !bCanAdaptUp && !bCanAdaptDown ) ) && History.MinEv == Exposure.AutoMinEv && History.MaxEv == Exposure.AutoMaxEv )
	{
		History.LastUse = ++ExposureUse;
		History.Frame = ExposureFrameId;
		return;
	}
	// 直接設定された極端な段数も倍率に変換できる範囲に収める。
	const float32 MinScale = NMath::Pow( 2.0f, NMath::Clamp( Exposure.AutoMinEv, FSceneExposure::MinEv, FSceneExposure::MaxEv ) );
	const float32 MaxScale = NMath::Pow( 2.0f, NMath::Clamp( Exposure.AutoMaxEv, FSceneExposure::MinEv, FSceneExposure::MaxEv ) );
	const float32 Values[12] = { FSceneExposure::TransitionEv, Seconds, bExposureHistory ? 0.0f : 1.0f, Rate, Exposure.AutoKey, MinScale, MaxScale, 0.0f, Exposure.AutoSpeedUp, Exposure.AutoSpeedDown }; // 方向は前回と目標の露出を比べて GPU が決める。
	// 全範囲かつ一様な白なら従来の基本測光を使い、計算用の資源も確保しない。
	const bool bTrim = Exposure.Mode == ESceneExposureMode::Histogram && ( Exposure.AutoLowPercent > 0.0f || Exposure.AutoHighPercent < 100.0f );
	int32 Measurement = 3 * MaxSizes + 1; // 順応処理へ渡す 1 画素。
	if ( ( bTrim || !Exposure.MeteringMask.IsWhite() ) && MeasureHistogram( Commands, Exposure ) )
	{
		Measurement = GetHistogramUavIndex() + 1;
	}
	else
	{
		// 基本測光は 16 × 16 の領域ごとに輝度の対数を足し、1 画素へ集計する。
		Transition( Commands, ExposureTextures[0].Get(), ExposureStates[0], D3D12_RESOURCE_STATE_RENDER_TARGET );
		DrawPass( Commands, MeasurePipeline.Get(), GetExposureRtv( 0 ), MeasureSize, MeasureSize, 3 * Selected + 1, Values );
		Transition( Commands, ExposureTextures[0].Get(), ExposureStates[0], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
		Transition( Commands, ExposureTextures[1].Get(), ExposureStates[1], D3D12_RESOURCE_STATE_RENDER_TARGET );
		DrawPass( Commands, ReducePipeline.Get(), GetExposureRtv( 1 ), 1, 1, 3 * MaxSizes, Values );
		Transition( Commands, ExposureTextures[1].Get(), ExposureStates[1], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	}
	// いまの露出（t2）から、目標へ近づけた露出を、もう 1 枚へ書く。
	const int32 Next = CurrentExposure ^ 1; // この視点の偶数・奇数の 2 枚だけを交互に使う。
	Transition( Commands, ExposureTextures[Next].Get(), ExposureStates[Next], D3D12_RESOURCE_STATE_RENDER_TARGET );
	DrawPass( Commands, AdaptPipeline.Get(), GetExposureRtv( Next ), 1, 1, Measurement, Values );
	Transition( Commands, ExposureTextures[Next].Get(), ExposureStates[Next], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	CurrentExposure = Next;
	History = { ExposureTargetId, ExposureViewId, Exposure.AutoMinEv, ++ExposureUse, ExposureFrameId, Next, Exposure.AutoMaxEv };
	bExposureHistory = true;
}

bool CDX12SceneColor::Resolve( ID3D12GraphicsCommandList *Commands, D3D12_CPU_DESCRIPTOR_HANDLE ColorRtv, const FSceneExposure &Exposure, float32 DeltaSeconds, const FSceneBloom &Bloom, bool bEnableFxaa )
{
	if ( !Commands || Selected < 0 || !Sets[Selected].Hdr )
	{
		return false;
	}
	FSized &Set = Sets[Selected];
	Transition( Commands, Set.Hdr.Get(), Set.HdrState, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	const bool bAuto = SelectExposureHistory( Exposure.IsAutomatic() && Exposure.IsValid() && ExposureTextures[0], DeltaSeconds );
	if ( bAuto )
	{
		Adapt( Commands, Exposure, DeltaSeconds );
	}
	// [0] = 固定の倍率（自動露出では、測って決めた露出に掛ける補正）。[1] = 1 なら自動露出（t2 の露出を掛ける）。[8] = bloom の強さ（0 ならにじませない）。[9] = bloom のしきい値
	const bool bBloom = Bloom.bEnabled && Bloom.IsValid() && Bloom.Intensity > 0.0f && EnsureBloom( Selected );
	const float32 Values[12] = { Exposure.GetMultiplier(), bAuto ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, bBloom ? Bloom.Intensity : 0.0f, Bloom.Threshold, 0.0f, 0.0f };
	if ( bBloom )
	{
		RunBloom( Commands, Values );
	}
	const bool bFxaa = bEnableFxaa && EnsureFxaaPipeline() && EnsureFxaaInput( Selected ); // 画像を確保できない場合は通常どおり書き戻す。
	if ( bFxaa )
	{
		Transition( Commands, Set.FxaaInput.Get(), Set.FxaaInputState, D3D12_RESOURCE_STATE_RENDER_TARGET );
	}
	DrawPass( Commands, ResolvePipeline.Get(), bFxaa ? GetFxaaRtv( Selected ) : ColorRtv, Set.Width, Set.Height, 3 * Selected + 1, Values );
	if ( bFxaa )
	{
		Transition( Commands, Set.FxaaInput.Get(), Set.FxaaInputState, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
		const bool bTimed = SegmentTimer && SegmentTimer->OpenFxaa( Commands ); // 補正本体を測り、画像の状態変更は含めない。
		DrawPass( Commands, FxaaPipeline.Get(), ColorRtv, Set.Width, Set.Height, GetFxaaSrvIndex( Selected ), Values );
		if ( bTimed )
		{
			SegmentTimer->CloseFxaa( Commands );
		}
	}
	return true;
}

D3D12_CPU_DESCRIPTOR_HANDLE CDX12SceneColor::GetRtv() const
{
	if ( !RtvHeap || Selected < 0 )
	{
		return D3D12_CPU_DESCRIPTOR_HANDLE {};
	}
	D3D12_CPU_DESCRIPTOR_HANDLE Rtv = RtvHeap->GetCPUDescriptorHandleForHeapStart();
	Rtv.ptr += static_cast<SIZE_T>( Selected ) * RtvStride;
	return Rtv;
}

void CDX12SceneColor::ReleaseSizedResources()
{
	for ( FSized &Set : Sets )
	{
		if ( Set.Hdr )
		{
			Retired.Add( MoveTemp( Set.Hdr ) );
		}
		if ( Set.Before )
		{
			Retired.Add( MoveTemp( Set.Before ) );
		}
		for ( Microsoft::WRL::ComPtr<ID3D12Resource> &Level : Set.Bloom )
		{
			if ( Level )
			{
				Retired.Add( MoveTemp( Level ) );
			}
		}
		if ( Set.FxaaInput )
		{
			Retired.Add( MoveTemp( Set.FxaaInput ) );
		}
		Set = FSized();
	}
	Selected = -1;
}

void CDX12SceneColor::TakeRetired( TArray<Microsoft::WRL::ComPtr<ID3D12Resource>> &Out )
{
	for ( Microsoft::WRL::ComPtr<ID3D12Resource> &Resource : Retired )
	{
		Out.Add( MoveTemp( Resource ) );
	}
	Retired.Empty();
}

void CDX12SceneColor::ResetAfterGPUIdle()
{
	ReleaseSizedResources();
	Retired.Empty();
	for ( Microsoft::WRL::ComPtr<ID3D12Resource> &Texture : ExposureTextures )
	{
		Texture.Reset();
	}
	for ( FExposureHistory& History : Histories )
	{
		History = {};
	}
	Histogram = {};
	ExposureUse = 0;
	CurrentExposure = 2;
	bExposureHistory = false;
	SetExposureView( 0, 0, 0 );
	SrvHeap.Reset();
	RtvHeap.Reset();
	BloomUpPipeline.Reset();
	BloomDownPipeline.Reset();
	BloomBrightPipeline.Reset();
	AdaptPipeline.Reset();
	ReducePipeline.Reset();
	MeasurePipeline.Reset();
	PendingFxaaVertex.Reset();
	FxaaPipeline.Reset();
	ResolvePipeline.Reset();
	PromotePipeline.Reset();
	RootSignature.Reset();
	Device.Reset();
}
