// SPDX-License-Identifier: MIT
#include "MazigatiEngineShaderSources.generated.h"
#include "DX12SceneColor.h"

#include "Library/Platform/DX12/Pipeline/Geometry/DX12GeometryPipelineStore.h"
#include "Library/Math/MathUtils.h"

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
	if ( FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "VS", "vs_5_0", 0, 0, &Vertex, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "PromotePS", "ps_5_0", 0, 0, &PromotePixel, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "ResolvePS", "ps_5_0", 0, 0, &ResolvePixel, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "MeasurePS", "ps_5_0", 0, 0, &MeasurePixel, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "ReducePS", "ps_5_0", 0, 0, &ReducePixel, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "AdaptPS", "ps_5_0", 0, 0, &AdaptPixel, nullptr ) ) )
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
	D3D12_ROOT_PARAMETER Parameters[3] = {};
	Parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t0・t1
	Parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	Parameters[0].DescriptorTable.NumDescriptorRanges = 1;
	Parameters[0].DescriptorTable.pDescriptorRanges = &Range;
	Parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; // b0: 露出の値 8 つ
	Parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	Parameters[1].Constants.ShaderRegister = 0;
	Parameters[1].Constants.Num32BitValues = 8;
	Parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // t2: 自動露出の、いまの露出
	Parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	Parameters[2].DescriptorTable.NumDescriptorRanges = 1;
	Parameters[2].DescriptorTable.pDescriptorRanges = &ExposureRange;
	D3D12_ROOT_SIGNATURE_DESC RootDesc = {};
	RootDesc.NumParameters = 3;
	RootDesc.pParameters = Parameters;
	Microsoft::WRL::ComPtr<ID3DBlob> Serialized;
	if ( FAILED( D3D12SerializeRootSignature( &RootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &Serialized, nullptr ) ) || FAILED( InDevice->CreateRootSignature( 0, Serialized->GetBufferPointer(), Serialized->GetBufferSize(), IID_PPV_ARGS( &RootSignature ) ) ) )
	{
		return false;
	}
	D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
	Desc.pRootSignature = RootSignature.Get();
	Desc.VS = { Vertex->GetBufferPointer(), Vertex->GetBufferSize() };
	Desc.SampleMask = UINT_MAX;
	Desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	Desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	Desc.RasterizerState.DepthClipEnable = TRUE;
	Desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	Desc.NumRenderTargets = 1;
	Desc.SampleDesc.Count = 1;
	const auto MakePipeline = [&]( ID3DBlob *Pixel, DXGI_FORMAT Format, Microsoft::WRL::ComPtr<ID3D12PipelineState> &Out )
	{
		Desc.PS = { Pixel->GetBufferPointer(), Pixel->GetBufferSize() };
		Desc.RTVFormats[0] = Format;
		return SUCCEEDED( InDevice->CreateGraphicsPipelineState( &Desc, IID_PPV_ARGS( &Out ) ) );
	};
	if ( !MakePipeline( PromotePixel.Get(), CDX12GeometryPipelineStore::SceneLinearFormat, PromotePipeline ) || !MakePipeline( ResolvePixel.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, ResolvePipeline )
		|| !MakePipeline( MeasurePixel.Get(), DXGI_FORMAT_R32G32_FLOAT, MeasurePipeline ) || !MakePipeline( ReducePixel.Get(), DXGI_FORMAT_R32G32_FLOAT, ReducePipeline )
		|| !MakePipeline( AdaptPixel.Get(), DXGI_FORMAT_R32_FLOAT, AdaptPipeline ) )
	{
		return false;
	}
	D3D12_DESCRIPTOR_HEAP_DESC RtvDesc = {};
	RtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	RtvDesc.NumDescriptors = MaxSizes + NumExposureTextures;
	D3D12_DESCRIPTOR_HEAP_DESC SrvDesc = {};
	SrvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	SrvDesc.NumDescriptors = 3 * MaxSizes + NumExposureTextures;
	SrvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	if ( FAILED( InDevice->CreateDescriptorHeap( &RtvDesc, IID_PPV_ARGS( &RtvHeap ) ) ) || FAILED( InDevice->CreateDescriptorHeap( &SrvDesc, IID_PPV_ARGS( &SrvHeap ) ) ) )
	{
		return false;
	}
	RtvStride = InDevice->GetDescriptorHandleIncrementSize( D3D12_DESCRIPTOR_HEAP_TYPE_RTV );
	SrvStride = InDevice->GetDescriptorHandleIncrementSize( D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV );
	Device = InDevice;
	if ( !CreateExposureTextures() )
	{
		ResetAfterGPUIdle();
		return false;
	}
	return true;
}

bool CDX12SceneColor::CreateExposureTextures()
{
	// [0] 測る画像（ブロックごとの、輝度の対数の和と、触れた割合の和）・[1] 1 画素に足したもの・[2][3] いまの露出（交互に書く）
	const DXGI_FORMAT Formats[NumExposureTextures] = { DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT };
	const int32 Sizes[NumExposureTextures] = { MeasureSize, 1, 1, 1 };
	D3D12_HEAP_PROPERTIES Heap = {};
	Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	for ( int32 Index = 0; Index < NumExposureTextures; ++Index )
	{
		D3D12_RESOURCE_DESC Desc = {};
		Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		Desc.Width = static_cast<UINT64>( Sizes[Index] );
		Desc.Height = static_cast<UINT>( Sizes[Index] );
		Desc.DepthOrArraySize = 1;
		Desc.MipLevels = 1;
		Desc.SampleDesc.Count = 1;
		Desc.Format = Formats[Index];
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
		View.Format = Formats[Index];
		D3D12_CPU_DESCRIPTOR_HANDLE Slot = SrvHeap->GetCPUDescriptorHandleForHeapStart();
		Slot.ptr += static_cast<SIZE_T>( 3 * MaxSizes + Index ) * SrvStride;
		Device->CreateShaderResourceView( ExposureTextures[Index].Get(), &View, Slot );
	}
	CurrentExposure = 2;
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

void CDX12SceneColor::DrawPass( ID3D12GraphicsCommandList *Commands, ID3D12PipelineState *Pipeline, D3D12_CPU_DESCRIPTOR_HANDLE Target, int32 Width, int32 Height, int32 Table, const float32 ( &Values )[8] )
{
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
	Commands->SetGraphicsRoot32BitConstants( 1, 8, Values, 0 );
	Commands->SetGraphicsRootDescriptorTable( 2, ExposureHandle );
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
	const float32 Values[8] = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
	DrawPass( Commands, PromotePipeline.Get(), GetRtv(), Set.Width, Set.Height, 3 * Selected, Values );
	return true;
}

void CDX12SceneColor::Adapt( ID3D12GraphicsCommandList *Commands, const FSceneExposure &Exposure, float32 DeltaSeconds )
{
	const float32 Seconds = NMath::IsFinite( DeltaSeconds ) ? NMath::Clamp( DeltaSeconds, 0.0f, 1.0f ) : 0.0f;
	const float32 Rate = 1.0f - NMath::Exp( -Seconds * Exposure.AutoSpeed ); // この時間で、目標へ近づく割合（対数で）
	// [2] = 1 なら、前の露出が無い（目標へ直接）。[3] = 近づく割合。[4] = 目標の明るさ。[5][6] = 自動の倍率の範囲
	const float32 Values[8] = { 1.0f, 0.0f, bExposureHistory ? 0.0f : 1.0f, Rate, Exposure.AutoKey, NMath::Pow( 2.0f, Exposure.AutoMinEv ), NMath::Pow( 2.0f, Exposure.AutoMaxEv ), 0.0f };
	// 測る: HDR の画像を 16 x 16 のブロックに分けて、触れた割合で重み付けした輝度の対数を足す
	Transition( Commands, ExposureTextures[0].Get(), ExposureStates[0], D3D12_RESOURCE_STATE_RENDER_TARGET );
	DrawPass( Commands, MeasurePipeline.Get(), GetExposureRtv( 0 ), MeasureSize, MeasureSize, 3 * Selected + 1, Values );
	// 1 画素へ足す
	Transition( Commands, ExposureTextures[0].Get(), ExposureStates[0], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	Transition( Commands, ExposureTextures[1].Get(), ExposureStates[1], D3D12_RESOURCE_STATE_RENDER_TARGET );
	DrawPass( Commands, ReducePipeline.Get(), GetExposureRtv( 1 ), 1, 1, 3 * MaxSizes, Values );
	// いまの露出（t2）から、目標へ近づけた露出を、もう 1 枚へ書く
	Transition( Commands, ExposureTextures[1].Get(), ExposureStates[1], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	const int32 Next = CurrentExposure == 2 ? 3 : 2;
	Transition( Commands, ExposureTextures[Next].Get(), ExposureStates[Next], D3D12_RESOURCE_STATE_RENDER_TARGET );
	DrawPass( Commands, AdaptPipeline.Get(), GetExposureRtv( Next ), 1, 1, 3 * MaxSizes + 1, Values );
	Transition( Commands, ExposureTextures[Next].Get(), ExposureStates[Next], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	CurrentExposure = Next;
	bExposureHistory = true;
}

bool CDX12SceneColor::Resolve( ID3D12GraphicsCommandList *Commands, D3D12_CPU_DESCRIPTOR_HANDLE ColorRtv, const FSceneExposure &Exposure, float32 DeltaSeconds )
{
	if ( !Commands || Selected < 0 || !Sets[Selected].Hdr )
	{
		return false;
	}
	FSized &Set = Sets[Selected];
	Transition( Commands, Set.Hdr.Get(), Set.HdrState, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	const bool bAuto = Exposure.Mode == ESceneExposureMode::Auto && Exposure.IsValid() && ExposureTextures[0];
	if ( bAuto )
	{
		Adapt( Commands, Exposure, DeltaSeconds );
	}
	// [0] = 固定の倍率（自動露出では、測って決めた露出に掛ける補正）。[1] = 1 なら自動露出（t2 の露出を掛ける）
	const float32 Values[8] = { Exposure.GetMultiplier(), bAuto ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
	DrawPass( Commands, ResolvePipeline.Get(), ColorRtv, Set.Width, Set.Height, 3 * Selected + 1, Values );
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
	bExposureHistory = false;
	SrvHeap.Reset();
	RtvHeap.Reset();
	AdaptPipeline.Reset();
	ReducePipeline.Reset();
	MeasurePipeline.Reset();
	ResolvePipeline.Reset();
	PromotePipeline.Reset();
	RootSignature.Reset();
	Device.Reset();
}
