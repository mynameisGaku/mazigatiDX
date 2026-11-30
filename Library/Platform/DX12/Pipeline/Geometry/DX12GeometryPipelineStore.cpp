// SPDX-License-Identifier: MIT
#include "MazigatiEngineShaderSources.generated.h"
#include "DX12GeometryPipelineStore.h"
#include "Library/Core/Types/Utility.h"
#include "Library/Platform/DX12/Pipeline/DX12BlendState.h"

bool CDX12GeometryPipelineStore::Initialize( ID3D12Device *InDevice )
{
	if ( Device || !InDevice || FAILED( InDevice->GetDeviceRemovedReason() ) )
	{
		return false;
	}
	Device = InDevice;
	const auto& Source = NEngineShaderSources::DX12_Geometry; // 透視補間はGPUが行う。完全な透明画素は色・深度のどちらも書かない。マスクは、描画先の画素の座標で読む（画像の外は薄めない）。
	if ( FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", nullptr, nullptr, "VS", "vs_5_0", 0, 0, &VertexShader, nullptr ) ) || FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", nullptr, nullptr, "PS", "ps_5_0", 0, 0, &PixelShader, nullptr ) ) || FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", nullptr, nullptr, "TexturePS", "ps_5_0", 0, 0, &TexturedPixelShader, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", nullptr, nullptr, "MaskedPS", "ps_5_0", 0, 0, &MaskedPixelShader, nullptr ) ) || FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", nullptr, nullptr, "MaskedTexturePS", "ps_5_0", 0, 0, &MaskedTexturedPixelShader, nullptr ) ) )
	{
		ResetAfterGPUIdle();
		return false;
	}
	const D3D_SHADER_MACRO Invert[] = { { "INVERT", "1" }, { nullptr, nullptr } }; // 描く色を反転する版。
	if ( FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", Invert, nullptr, "PS", "ps_5_0", 0, 0, &InvertedPixelShader, nullptr ) ) || FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", Invert, nullptr, "TexturePS", "ps_5_0", 0, 0, &InvertedTexturedPixelShader, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", Invert, nullptr, "MaskedPS", "ps_5_0", 0, 0, &InvertedMaskedPixelShader, nullptr ) ) || FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", Invert, nullptr, "MaskedTexturePS", "ps_5_0", 0, 0, &InvertedMaskedTexturedPixelShader, nullptr ) ) )
	{
		ResetAfterGPUIdle();
		return false;
	}
	const D3D_SHADER_MACRO MultiplyAlpha[] = { { "MULA", "1" }, { nullptr, nullptr } }; // 色へアルファを掛けて乗算する版。
	if ( FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", MultiplyAlpha, nullptr, "PS", "ps_5_0", 0, 0, &MultiplyAlphaPixelShader, nullptr ) ) || FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", MultiplyAlpha, nullptr, "TexturePS", "ps_5_0", 0, 0, &MultiplyAlphaTexturedPixelShader, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", MultiplyAlpha, nullptr, "MaskedPS", "ps_5_0", 0, 0, &MultiplyAlphaMaskedPixelShader, nullptr ) ) || FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", MultiplyAlpha, nullptr, "MaskedTexturePS", "ps_5_0", 0, 0, &MultiplyAlphaMaskedTexturedPixelShader, nullptr ) ) )
	{
		ResetAfterGPUIdle();
		return false;
	}
	// 標準見た目の 3D の区間: 同じ色を、線形の光へ直して書く版（反転・アルファを掛ける版も）
	const D3D_SHADER_MACRO Linear[] = { { "LINEAR_OUTPUT", "1" }, { nullptr, nullptr } };
	const D3D_SHADER_MACRO LinearInvert[] = { { "LINEAR_OUTPUT", "1" }, { "INVERT", "1" }, { nullptr, nullptr } };
	const D3D_SHADER_MACRO LinearMultiplyAlpha[] = { { "LINEAR_OUTPUT", "1" }, { "MULA", "1" }, { nullptr, nullptr } };
	if ( FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", Linear, nullptr, "PS", "ps_5_0", 0, 0, &LinearPixelShader, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", Linear, nullptr, "TexturePS", "ps_5_0", 0, 0, &LinearTexturedPixelShader, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", LinearInvert, nullptr, "PS", "ps_5_0", 0, 0, &LinearInvertedPixelShader, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", LinearInvert, nullptr, "TexturePS", "ps_5_0", 0, 0, &LinearInvertedTexturedPixelShader, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", LinearMultiplyAlpha, nullptr, "PS", "ps_5_0", 0, 0, &LinearMultiplyAlphaPixelShader, nullptr ) )
		|| FAILED( D3DCompile( Source, sizeof( Source ) - 1, "Geometry", LinearMultiplyAlpha, nullptr, "TexturePS", "ps_5_0", 0, 0, &LinearMultiplyAlphaTexturedPixelShader, nullptr ) ) )
	{
		ResetAfterGPUIdle();
		return false;
	}
	D3D12_DESCRIPTOR_RANGE Ranges[3] = {}; // 画像と補間を独立したheapから参照する。3つ目は、マスクの画像（t1）。
	Ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	Ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
	Ranges[2].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	Ranges[2].BaseShaderRegister = 1;
	D3D12_ROOT_PARAMETER Parameters[4] = {}; // t0・s0・t1をピクセルシェーダーへ渡し、4つ目は、マスクの値（b0）。
	for ( int32 Index = 0; Index < 3; ++Index )
	{
		Ranges[Index].NumDescriptors = 1;
		Parameters[Index].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		Parameters[Index].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		Parameters[Index].DescriptorTable.NumDescriptorRanges = 1;
		Parameters[Index].DescriptorTable.pDescriptorRanges = &Ranges[Index];
	}
	Parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	Parameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	Parameters[3].Constants.Num32BitValues = 4;
	D3D12_ROOT_SIGNATURE_DESC RootDesc = {}; // 画像なしのPSではdescriptorを参照しない。
	RootDesc.NumParameters = 4;
	RootDesc.pParameters = Parameters;
	RootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
	Microsoft::WRL::ComPtr<ID3DBlob> Serialized; // GPUへ渡す設定。
	if ( FAILED( D3D12SerializeRootSignature( &RootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &Serialized, nullptr ) ) || FAILED( Device->CreateRootSignature( 0, Serialized->GetBufferPointer(), Serialized->GetBufferSize(), IID_PPV_ARGS( &RootSignature ) ) ) )
	{
		ResetAfterGPUIdle();
		return false;
	}

	return true;
}

ID3D12RootSignature *CDX12GeometryPipelineStore::GetRootSignature() const
{
	return RootSignature.Get();
}

void CDX12GeometryPipelineStore::ResetAfterGPUIdle()
{
	Pipelines.Reset();
	NumSceneLinearPipelines = 0;
	LinearMultiplyAlphaTexturedPixelShader.Reset();
	LinearMultiplyAlphaPixelShader.Reset();
	LinearInvertedTexturedPixelShader.Reset();
	LinearInvertedPixelShader.Reset();
	LinearTexturedPixelShader.Reset();
	LinearPixelShader.Reset();
	MultiplyAlphaMaskedTexturedPixelShader.Reset();
	MultiplyAlphaMaskedPixelShader.Reset();
	MultiplyAlphaTexturedPixelShader.Reset();
	MultiplyAlphaPixelShader.Reset();
	InvertedMaskedTexturedPixelShader.Reset();
	InvertedMaskedPixelShader.Reset();
	InvertedTexturedPixelShader.Reset();
	InvertedPixelShader.Reset();
	MaskedTexturedPixelShader.Reset();
	MaskedPixelShader.Reset();
	TexturedPixelShader.Reset();
	PixelShader.Reset();
	VertexShader.Reset();
	RootSignature.Reset();
	Device.Reset();
}

ID3D12PipelineState *CDX12GeometryPipelineStore::GetOrCreatePipeline( const FGeometryDrawState &State, bool bTextured, bool bSceneLinear )
{
	if ( !Device || FAILED( Device->GetDeviceRemovedReason() ) || State.Topology > EGeometryTopology::Triangles || State.Compare > EGeometryCompare::Always || State.Culling > EGeometryCulling::FrontFaces || State.AddressU > EGeometryTextureAddress::Border || State.AddressV > EGeometryTextureAddress::Border || State.Blend > EGeometryBlend::Custom || ( State.bAlphaBlend && State.Blend == EGeometryBlend::Custom && !State.CustomBlend.IsValid() ) )
	{
		return nullptr;
	}
	FGeometryPipelineKey Key; // PSOを決める全要素を含める。補間はsamplerで指定するためPSOに入れない。
	Key.State = ( static_cast<uint64>( static_cast<uint32>( State.DepthBias ) ) << 32 ) | static_cast<uint64>( State.Topology ) | ( static_cast<uint64>( State.Compare ) << 2 ) | ( static_cast<uint64>( State.Culling ) << 5 ) | ( static_cast<uint64>( State.bTestDepth ) << 7 ) | ( static_cast<uint64>( State.bWriteDepth ) << 8 ) | ( static_cast<uint64>( State.bAlphaBlend ) << 9 ) | ( static_cast<uint64>( bTextured ) << 10 ) | ( static_cast<uint64>( State.bAlphaBlend ? State.Blend : EGeometryBlend::Alpha ) << 11 ) | ( static_cast<uint64>( State.Mask.IsActive() ) << 15 );
	Key.Custom = State.bAlphaBlend && State.Blend == EGeometryBlend::Custom ? State.CustomBlend.Pack() : 0;
	Key.bSceneLinear = bSceneLinear;
	if ( bSceneLinear && State.Mask.IsActive() )
	{
		return nullptr; // マスクは 2D だけ（3D の区間では使わない）
	}
	if ( const auto *Found = Pipelines.Find( Key ) )
	{
		return Found->Resource.Get();
	}
	const int32 NumSameKind = bSceneLinear ? NumSceneLinearPipelines : Pipelines.Num() - NumSceneLinearPipelines; // 3D の区間の版が、従来の版の枠を使わないように、種類ごとに数える
	if ( NumSameKind >= 128 )
	{
		return nullptr;
	}
	const D3D12_INPUT_ELEMENT_DESC Elements[] = { { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }, { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }, { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 20, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 } }; // 共通頂点の配置。
	D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {}; // 状態を呼び出し単位で固定する。
	Desc.pRootSignature = RootSignature.Get();
	Desc.VS = { VertexShader->GetBufferPointer(), VertexShader->GetBufferSize() };
	const bool bMasked = State.Mask.IsActive(); // マスクの有無でもPSを分ける。
	const bool bInverted = State.bAlphaBlend && State.Blend == EGeometryBlend::Invert;
	const bool bMultiplyAlpha = State.bAlphaBlend && State.Blend == EGeometryBlend::MultiplyAlpha; // 色の側でアルファを掛ける版。 // 色の反転の有無でもPSを分ける（Blend は鍵に入っているので、PSOも分かれる）。
	ID3DBlob *Pixel = bMultiplyAlpha ? ( bMasked ? ( bTextured ? MultiplyAlphaMaskedTexturedPixelShader.Get() : MultiplyAlphaMaskedPixelShader.Get() ) : ( bTextured ? MultiplyAlphaTexturedPixelShader.Get() : MultiplyAlphaPixelShader.Get() ) )
		: bInverted ? ( bMasked ? ( bTextured ? InvertedMaskedTexturedPixelShader.Get() : InvertedMaskedPixelShader.Get() ) : ( bTextured ? InvertedTexturedPixelShader.Get() : InvertedPixelShader.Get() ) )
		: ( bMasked ? ( bTextured ? MaskedTexturedPixelShader.Get() : MaskedPixelShader.Get() ) : ( bTextured ? TexturedPixelShader.Get() : PixelShader.Get() ) ); // 画像の有無でPSを固定する。
	if ( bSceneLinear )
	{
		Pixel = bMultiplyAlpha ? ( bTextured ? LinearMultiplyAlphaTexturedPixelShader.Get() : LinearMultiplyAlphaPixelShader.Get() )
			: bInverted ? ( bTextured ? LinearInvertedTexturedPixelShader.Get() : LinearInvertedPixelShader.Get() )
			: ( bTextured ? LinearTexturedPixelShader.Get() : LinearPixelShader.Get() );
	}
	Desc.PS = { Pixel->GetBufferPointer(), Pixel->GetBufferSize() };
	Desc.InputLayout = { Elements, 3 };
	Desc.SampleMask = UINT_MAX;
	Desc.PrimitiveTopologyType = State.Topology == EGeometryTopology::Points  ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT
								 : State.Topology == EGeometryTopology::Lines ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE
																			  : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	Desc.RasterizerState.CullMode = State.Culling == EGeometryCulling::BackFaces	? D3D12_CULL_MODE_BACK
									: State.Culling == EGeometryCulling::FrontFaces ? D3D12_CULL_MODE_FRONT
																					: D3D12_CULL_MODE_NONE;
	Desc.RasterizerState.DepthClipEnable = TRUE;
	Desc.RasterizerState.DepthBias = State.DepthBias;
	Desc.DepthStencilState.DepthEnable = State.bTestDepth || State.bWriteDepth;
	Desc.DepthStencilState.DepthWriteMask = State.bWriteDepth ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
	Desc.DepthStencilState.DepthFunc = State.bTestDepth ? static_cast<D3D12_COMPARISON_FUNC>( static_cast<int32>( State.Compare ) + 1 ) : D3D12_COMPARISON_FUNC_ALWAYS;
	Desc.DepthStencilState.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
	Desc.DepthStencilState.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
	Desc.DepthStencilState.FrontFace = { D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS };
	Desc.DepthStencilState.BackFace = Desc.DepthStencilState.FrontFace;
	NDX12BlendState::Configure( Desc.BlendState.RenderTarget[0], State.bAlphaBlend, State.Blend, State.CustomBlend ); // 混ぜ方は、利用者のシェーダーと同じ表。
	if ( bSceneLinear )
	{
		// 3D の区間: 色は、決めた混ぜ方（線形の光で混ざる）。アルファは「3D が触れた割合」
		//   アルファ合成（乗算済みも）: 2D と同じ over で積む（a + 今 x (1 - a)）。半透明を重ねるほど増え、最終の色のうち 3D から来た割合になる
		//   それ以外（上書き・加算・乗算など）: max で残す（加算の光も、触れた分だけトーンマップされる）
		D3D12_RENDER_TARGET_BLEND_DESC &Blend = Desc.BlendState.RenderTarget[0];
		if ( !Blend.BlendEnable )
		{
			Blend.BlendEnable = TRUE;
			Blend.SrcBlend = D3D12_BLEND_ONE;
			Blend.DestBlend = D3D12_BLEND_ZERO;
			Blend.BlendOp = D3D12_BLEND_OP_ADD;
		}
		const bool bOver = State.bAlphaBlend && ( State.Blend == EGeometryBlend::Alpha || State.Blend == EGeometryBlend::PremultipliedAlpha );
		Blend.SrcBlendAlpha = D3D12_BLEND_ONE;
		Blend.DestBlendAlpha = bOver ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_ONE;
		Blend.BlendOpAlpha = bOver ? D3D12_BLEND_OP_ADD : D3D12_BLEND_OP_MAX;
	}
	Desc.NumRenderTargets = 1;
	Desc.RTVFormats[0] = bSceneLinear ? SceneLinearFormat : DXGI_FORMAT_R8G8B8A8_UNORM;
	Desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
	Desc.SampleDesc.Count = 1;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> Pipeline; // 失敗時はキャッシュを変更しない。
	if ( FAILED( Device->CreateGraphicsPipelineState( &Desc, IID_PPV_ARGS( &Pipeline ) ) ) )
	{
		return nullptr;
	}
	ID3D12PipelineState *Result = Pipeline.Get(); // キャッシュへ所有権を渡す前の借用値。
	Pipelines.Add( Key, FPipelineRecord{ MoveTemp( Pipeline ) } );
	if ( bSceneLinear )
	{
		++NumSceneLinearPipelines;
	}
	return Result;
}
