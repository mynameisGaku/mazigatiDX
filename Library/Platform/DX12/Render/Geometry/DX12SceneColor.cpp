// SPDX-License-Identifier: MIT
#include "MazigatiEngineShaderSources.generated.h"
#include "DX12SceneColor.h"

#include "Library/Platform/DX12/Pipeline/Geometry/DX12GeometryPipelineStore.h"
#include "Library/Math/MathUtils.h"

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
	if ( FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "VS", "vs_5_0", 0, 0, &Vertex, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "PromotePS", "ps_5_0", 0, 0, &PromotePixel, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "SceneColor", nullptr, nullptr, "ResolvePS", "ps_5_0", 0, 0, &ResolvePixel, nullptr ) ) )
	{
		return false;
	}
	D3D12_DESCRIPTOR_RANGE Range = {};
	Range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	Range.NumDescriptors = 2;
	D3D12_ROOT_PARAMETER Parameters[2] = {};
	Parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	Parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	Parameters[0].DescriptorTable.NumDescriptorRanges = 1;
	Parameters[0].DescriptorTable.pDescriptorRanges = &Range;
	Parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; // b0: 書き戻しの値（露出）
	Parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	Parameters[1].Constants.ShaderRegister = 0;
	Parameters[1].Constants.Num32BitValues = 4;
	D3D12_ROOT_SIGNATURE_DESC RootDesc = {};
	RootDesc.NumParameters = 2;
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
	Desc.PS = { PromotePixel->GetBufferPointer(), PromotePixel->GetBufferSize() };
	Desc.RTVFormats[0] = CDX12GeometryPipelineStore::SceneLinearFormat;
	if ( FAILED( InDevice->CreateGraphicsPipelineState( &Desc, IID_PPV_ARGS( &PromotePipeline ) ) ) )
	{
		return false;
	}
	Desc.PS = { ResolvePixel->GetBufferPointer(), ResolvePixel->GetBufferSize() };
	Desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
	if ( FAILED( InDevice->CreateGraphicsPipelineState( &Desc, IID_PPV_ARGS( &ResolvePipeline ) ) ) )
	{
		return false;
	}
	D3D12_DESCRIPTOR_HEAP_DESC RtvDesc = {};
	RtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	RtvDesc.NumDescriptors = MaxSizes;
	D3D12_DESCRIPTOR_HEAP_DESC SrvDesc = {};
	SrvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	SrvDesc.NumDescriptors = 3 * MaxSizes;
	SrvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	if ( FAILED( InDevice->CreateDescriptorHeap( &RtvDesc, IID_PPV_ARGS( &RtvHeap ) ) ) || FAILED( InDevice->CreateDescriptorHeap( &SrvDesc, IID_PPV_ARGS( &SrvHeap ) ) ) )
	{
		return false;
	}
	RtvStride = InDevice->GetDescriptorHandleIncrementSize( D3D12_DESCRIPTOR_HEAP_TYPE_RTV );
	SrvStride = InDevice->GetDescriptorHandleIncrementSize( D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV );
	Device = InDevice;
	return true;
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

void CDX12SceneColor::DrawFullScreen( ID3D12GraphicsCommandList *Commands, ID3D12PipelineState *Pipeline, D3D12_CPU_DESCRIPTOR_HANDLE Target, int32 FirstDescriptor, float32 Exposure )
{
	const FSized &Set = Sets[Selected];
	const D3D12_VIEWPORT Viewport = { 0.0f, 0.0f, static_cast<float32>( Set.Width ), static_cast<float32>( Set.Height ), 0.0f, 1.0f };
	const D3D12_RECT Scissor = { 0, 0, static_cast<LONG>( Set.Width ), static_cast<LONG>( Set.Height ) };
	Commands->OMSetRenderTargets( 1, &Target, FALSE, nullptr );
	Commands->RSSetViewports( 1, &Viewport );
	Commands->RSSetScissorRects( 1, &Scissor );
	ID3D12DescriptorHeap *Heaps[] = { SrvHeap.Get() };
	Commands->SetDescriptorHeaps( 1, Heaps );
	Commands->SetGraphicsRootSignature( RootSignature.Get() );
	D3D12_GPU_DESCRIPTOR_HANDLE Table = SrvHeap->GetGPUDescriptorHandleForHeapStart();
	Table.ptr += static_cast<UINT64>( 3 * Selected + FirstDescriptor ) * SrvStride;
	Commands->SetGraphicsRootDescriptorTable( 0, Table );
	const float32 Values[4] = { Exposure, 0.0f, 0.0f, 0.0f };
	Commands->SetGraphicsRoot32BitConstants( 1, 4, Values, 0 );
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
	DrawFullScreen( Commands, PromotePipeline.Get(), GetRtv(), 0, 1.0f );
	return true;
}

bool CDX12SceneColor::Resolve( ID3D12GraphicsCommandList *Commands, D3D12_CPU_DESCRIPTOR_HANDLE ColorRtv, float32 Exposure )
{
	if ( !Commands || Selected < 0 || !Sets[Selected].Hdr )
	{
		return false;
	}
	FSized &Set = Sets[Selected];
	Transition( Commands, Set.Hdr.Get(), Set.HdrState, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	DrawFullScreen( Commands, ResolvePipeline.Get(), ColorRtv, 1, NMath::IsFinite( Exposure ) && Exposure > 0.0f ? Exposure : 1.0f );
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
	SrvHeap.Reset();
	RtvHeap.Reset();
	ResolvePipeline.Reset();
	PromotePipeline.Reset();
	RootSignature.Reset();
	Device.Reset();
}
