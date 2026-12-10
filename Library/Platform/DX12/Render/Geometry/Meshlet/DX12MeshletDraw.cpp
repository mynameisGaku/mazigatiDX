// SPDX-License-Identifier: MIT
#include "DX12MeshletDraw.h"
#include "Library/Platform/DX12/Render/Geometry/Occlusion/DX12HierarchicalDepthSnapshot.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Memory/Memory.h"
#include "Library/Core/Render/GraphicsPipelineDraw.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Math/MathUtils.h"
#include "Library/Platform/DX12/DX12Log.h"
#include "Library/Platform/DX12/Resource/Upload/DX12UploadArena.h"
#include "Library/Platform/System/CommandLine.h"
#include "MazigatiEngineShaderSources.generated.h"
#include <d3dcompiler.h>

namespace
{
	constexpr uint32 MaxCommands = 16 * 1024; // 1 材質範囲の引数領域の上限。超えた場合は通常描画に戻す。
	constexpr uint32 CullGroupSize = 64; // MeshletCull.hlsl の 1 グループが調べる範囲数。
	static_assert( sizeof( D3D12_DRAW_INDEXED_ARGUMENTS ) == 20 ); // HLSL が書く引数 1 件のバイト数。

	// 計算シェーダーが ByteAddressBuffer から読む 1 件の値。
	struct FMeshletCullInput
	{
		float32 Sphere[4]; // ローカルの中心 xyz と半径。
		uint32 FirstIndex; // この描画の添字ビュー内の先頭。
		uint32 NumIndices; // 見える場合に描く添字数。
	};
	static_assert( sizeof( FMeshletCullInput ) == 24 ); // MeshletCull.hlsl とそろえる。

	// 面の向きも調べる場合の追加データ。通常の視錐台判定は従来の 24 バイトだけを転送する。
	struct FMeshletConeInput
	{
		float32 Cone[4]; // 法線の軸 xyz と、軸・面法線の内積の下限。
		float32 MinTriangleDoubleArea; // 元の各三角形の外積の長さの下限。
	};
	static_assert( sizeof( FMeshletConeInput ) == 20 ); // MeshletCull.hlsl は範囲に続く 5 DWORD を読む。

	// 判定用 root constants の配置。定数バッファの行を 16 バイトでそろえる。
	struct FMeshletCullConstants
	{
		float32 ClipColumns[4][4]; // ローカルからクリップへの変換を列ごとに渡す。
		uint32 Settings[4]; // x が候補数、y が入力の間隔。
		float32 Facing[4]; // 面の向きを調べる 4 個の係数。
		float32 FacingMagnitude[4]; // 係数の丸め誤差の計算に使う大きさ。
		float32 RasterError; // この viewport の正規化座標で、各頂点の画素格子への丸めを覆う量。
	};

	// 表裏・遮蔽の判定で、頂点シェーダーと異なる行列として扱われうる値を除く。
	bool HasStableClipCoefficients( const float32 *Clip )
	{
		for ( int32 Index = 0; Index < 16; ++Index )
		{
			const float32 Coefficient = Clip[Index]; // シェーダーの演算で 0 に丸められる係数は使わない。
			if ( !NMath::IsFinite( Coefficient ) || ( Coefficient != 0.0f && NMath::Abs( Coefficient ) < TNumericLimits<float32>::Min() ) )
			{
				return false;
			}
		}
		return true;
	}

	// クリップの x, y, w を作る 3 列の小行列式から、表裏を決める係数を求める。
	// ローカルの面法線 N と Facing.xyz + P * Facing.w の内積の符号が、透視除算後の三角形の向きに一致する。
	bool PrepareConeProjection( const float32 *Clip, EGeometryCulling Culling, const D3D12_VIEWPORT *Viewport, CDX12MeshletDraw::FPrepared &Batch )
	{
		if ( !Viewport || ( Culling != EGeometryCulling::BackFaces && Culling != EGeometryCulling::FrontFaces ) || !NMath::IsFinite( Viewport->TopLeftX ) || !NMath::IsFinite( Viewport->TopLeftY ) || !NMath::IsFinite( Viewport->Width ) || !NMath::IsFinite( Viewport->Height ) || Viewport->Width <= 0.0f || Viewport->Height <= 0.0f )
		{
			return false;
		}
		if ( !HasStableClipCoefficients( Clip ) )
		{
			return false;
		}
		const float64 Sign = Culling == EGeometryCulling::BackFaces ? 1.0 : -1.0; // この PSO は画面上の時計回りを表とする。
		constexpr int32 Rows[4][3] = { { 1, 2, 3 }, { 2, 0, 3 }, { 0, 1, 3 }, { 0, 1, 2 } }; // 定数 3 成分と、位置に掛ける係数の各行。
		for ( int32 Component = 0; Component < 4; ++Component )
		{
			const float32 *A = Clip + Rows[Component][0] * 4; // この小行列の先頭行。
			const float32 *B = Clip + Rows[Component][1] * 4; // 第 2 行。
			const float32 *C = Clip + Rows[Component][2] * 4; // 第 3 行。
			const float64 Products[] = { static_cast<float64>( A[0] ) * B[1] * C[3], static_cast<float64>( A[1] ) * B[3] * C[0], static_cast<float64>( A[3] ) * B[0] * C[1], -static_cast<float64>( A[3] ) * B[1] * C[0], -static_cast<float64>( A[1] ) * B[0] * C[3], -static_cast<float64>( A[0] ) * B[3] * C[1] }; // 正と負の順列を同じ精度で足す。
			float64 Minor = 0.0; // 係数の符号付きの値。
			float64 Magnitude = 0.0; // 打ち消す前の大きさ。
			for ( float64 Product : Products )
			{
				Minor += Product;
				Magnitude += NMath::Abs( Product );
			}
			if ( Magnitude > TNumericLimits<float32>::Max() || ( Magnitude > 0.0 && Magnitude < TNumericLimits<float32>::Min() ) )
			{
				return false;
			}
			Batch.Facing[Component] = static_cast<float32>( Sign * Minor );
			Batch.FacingMagnitude[Component] = static_cast<float32>( Magnitude );
		}
		constexpr float32 Subpixel = 1.0f / ( 1u << D3D12_SUBPIXEL_FRACTIONAL_BIT_COUNT ); // D3D の頂点位置を丸める画素格子の幅。
		const float32 ErrorX = 2.0f * ( Subpixel + 1.0e-6f * ( NMath::Abs( Viewport->TopLeftX ) + Viewport->Width ) ) / Viewport->Width; // viewport 変換の丸めも正規化座標へ戻す。
		const float32 ErrorY = 2.0f * ( Subpixel + 1.0e-6f * ( NMath::Abs( Viewport->TopLeftY ) + Viewport->Height ) ) / Viewport->Height; // 高さと原点が横方向と異なる場合も覆う。
		const float32 Error = NMath::Max( ErrorX, ErrorY ); // 両軸の誤差を覆う量。
		if ( !NMath::IsFinite( Error ) || Error <= 0.0f )
		{
			return false;
		}
		Batch.RasterError = Error;
		return true;
	}

	// 深度を作った描画面が、現在の viewport の全画素・深度範囲に対応しているかを返す。
	bool MatchesDepthViewport( const FDX12HierarchicalDepthSnapshot &Depth, const D3D12_VIEWPORT &Viewport )
	{
		const bool bValidSize = Depth.Width && Depth.Height && Depth.Width <= D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION && Depth.Height <= D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION; // シェーダーが走査できる元画像の大きさ。
		return bValidSize && Viewport.TopLeftX == 0.0f && Viewport.TopLeftY == 0.0f && Viewport.Width == static_cast<float32>( Depth.Width ) && Viewport.Height == static_cast<float32>( Depth.Height ) && Viewport.MinDepth == 0.0f && Viewport.MaxDepth == 1.0f;
	}

	// 同じソースから必要な束縛だけを持つ判定用シェーダーとパイプラインを作る。
	bool CreateCullPipeline( ID3D12Device *Device, bool bDepth, Microsoft::WRL::ComPtr<ID3D12RootSignature> &OutRoot, Microsoft::WRL::ComPtr<ID3D12PipelineState> &OutPipeline )
	{
		const auto &Source = NEngineShaderSources::DX12_MeshletCull; // 配布物にも含まれる判定の式。
		const D3D_SHADER_MACRO DepthVariant[] = { { "USE_HIERARCHICAL_DEPTH", "1" }, { nullptr, nullptr } }; // 既定版には階層深度の読み取りを含めない。
		Microsoft::WRL::ComPtr<ID3DBlob> Shader; // パイプライン作成に渡すシェーダー。
		if ( FAILED( D3DCompile( Source, sizeof( Source ) - 1, "MeshletCull.hlsl", bDepth ? DepthVariant : nullptr, nullptr, "CullMeshletsCS", "cs_5_0", 0, 0, &Shader, nullptr ) ) )
		{
			return false;
		}
		D3D12_ROOT_PARAMETER Parameters[4] = {}; // 入力 t0、出力 u0、定数 b0、遮蔽を調べる場合は深度 t1。
		Parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		Parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
		Parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		Parameters[2].Constants.Num32BitValues = sizeof( FMeshletCullConstants ) / sizeof( uint32 );
		Parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		Parameters[3].Descriptor.ShaderRegister = 1; // 生バッファに詰めた最遠深度を t1 から読む。
		D3D12_ROOT_SIGNATURE_DESC Desc = {}; // 描画の記述子ヒープを切り替えずに計算する。
		Desc.NumParameters = bDepth ? 4 : 3;
		Desc.pParameters = Parameters;
		Microsoft::WRL::ComPtr<ID3DBlob> Serialized; // ルート署名を作るためのバイト列。
		if ( FAILED( D3D12SerializeRootSignature( &Desc, D3D_ROOT_SIGNATURE_VERSION_1, &Serialized, nullptr ) ) || FAILED( Device->CreateRootSignature( 0, Serialized->GetBufferPointer(), Serialized->GetBufferSize(), IID_PPV_ARGS( &OutRoot ) ) ) )
		{
			return false;
		}
		D3D12_COMPUTE_PIPELINE_STATE_DESC Pipeline = {}; // 同じ描画命令列から使う判定用の状態。
		Pipeline.pRootSignature = OutRoot.Get();
		Pipeline.CS = { Shader->GetBufferPointer(), Shader->GetBufferSize() };
		return SUCCEEDED( Device->CreateComputePipelineState( &Pipeline, IID_PPV_ARGS( &OutPipeline ) ) );
	}

	// 同じ命令列内での計算と描画に合わせ、一時バッファの用途を切り替える。
	void TransitionArguments( ID3D12GraphicsCommandList *Commands, ID3D12Resource *Arguments, D3D12_RESOURCE_STATES Before, D3D12_RESOURCE_STATES After )
	{
		D3D12_RESOURCE_BARRIER Barrier = {}; // 引数バッファ 1 本の遷移。
		Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		Barrier.Transition = { Arguments, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, Before, After };
		Commands->ResourceBarrier( 1, &Barrier );
	}
}

void CDX12MeshletDraw::Initialize( ID3D12Device *InDevice )
{
	Device = InDevice;
}

bool CDX12MeshletDraw::EnsureSignature() const
{
	if ( bTriedSignature )
	{
		return Signature != nullptr;
	}
	bTriedSignature = true;
	D3D12_INDIRECT_ARGUMENT_DESC Argument = {}; // 頂点・添字・ルートの束縛を変えない。
	Argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
	D3D12_COMMAND_SIGNATURE_DESC Desc = {}; // D3D12 の添字付き引数を隙間なく並べる。
	Desc.ByteStride = sizeof( D3D12_DRAW_INDEXED_ARGUMENTS );
	Desc.NumArgumentDescs = 1;
	Desc.pArgumentDescs = &Argument;
	return SUCCEEDED( Device->CreateCommandSignature( &Desc, nullptr, IID_PPV_ARGS( &Signature ) ) );
}

bool CDX12MeshletDraw::EnsureCullPipeline() const
{
	if ( bTriedCullPipeline )
	{
		return CullArguments != nullptr;
	}
	bTriedCullPipeline = true;
	if ( !CreateCullPipeline( Device, false, CullRoot, CullPipeline ) )
	{
		return false;
	}
	D3D12_HEAP_PROPERTIES Heap = {}; // GPU が書いて、そのまま間接描画で読む。
	Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	Heap.CreationNodeMask = 1;
	Heap.VisibleNodeMask = 1;
	D3D12_RESOURCE_DESC Buffer = {}; // 同じ DIRECT キューで順番に使う固定容量の引数領域。
	Buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	Buffer.Width = MaxCommands * sizeof( D3D12_DRAW_INDEXED_ARGUMENTS );
	Buffer.Height = 1;
	Buffer.DepthOrArraySize = 1;
	Buffer.MipLevels = 1;
	Buffer.SampleDesc.Count = 1;
	Buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	Buffer.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	return SUCCEEDED( Device->CreateCommittedResource( &Heap, D3D12_HEAP_FLAG_NONE, &Buffer, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS( &CullArguments ) ) );
}

bool CDX12MeshletDraw::EnsureDepthCullPipeline() const
{
	if ( !bTriedDepthCullPipeline )
	{
		bTriedDepthCullPipeline = true;
		CreateCullPipeline( Device, true, DepthCullRoot, DepthCullPipeline );
	}
	return DepthCullPipeline != nullptr;
}

bool CDX12MeshletDraw::Prepare( const FGraphicsPipelineDraw &Draw, uint64 IndexStride, CDX12UploadArena *UploadArena, uint64 Ticket, uint64 MaxUploadBytes, uint64 &UsedUploadBytes, FPrepared &Out, EGeometryCulling Culling, const D3D12_VIEWPORT *Viewport, const FDX12HierarchicalDepthSnapshot *HierarchicalDepth ) const
{
	const uint32 Count = static_cast<uint32>( Draw.Meshlets.Num() ); // 材質範囲を覆うまとまりの数。
	const bool bCull = Draw.MeshletClipMatrix != nullptr; // 視錐台判定を指定されたか。
	FPrepared Batch; // 準備に失敗したときは呼び出し元の値を保つ。
	const bool bCone = bCull && Draw.bCullMeshletNormalCones && PrepareConeProjection( Draw.MeshletClipMatrix, Culling, Viewport, Batch ); // 片面を描く PSO の有効な viewport でだけ使う。
	const uint64 UploadStride = bCull ? sizeof( FMeshletCullInput ) + ( bCone ? sizeof( FMeshletConeInput ) : 0 ) : sizeof( D3D12_DRAW_INDEXED_ARGUMENTS ); // 転送する 1 件の大きさ。
	const uint64 UploadAlignment = bCull ? D3D12_RAW_UAV_SRV_BYTE_ALIGNMENT : 4; // GPU の生バイト入力と、間接描画の引数に必要な境界。
	const uint64 RequiredBytes = Count * UploadStride; // この 1 回で転送する引数または境界球の総量。
	if ( !Device || !UploadArena || Ticket == 0 || Count == 0 || Count > MaxCommands || !Draw.Meshlets.GetData() || Draw.InstanceCount != 1 || ( IndexStride != 2 && IndexStride != 4 ) || Draw.IndexOffset % IndexStride != 0 || UsedUploadBytes > MaxUploadBytes || RequiredBytes + UploadAlignment > MaxUploadBytes - UsedUploadBytes )
	{
		return false;
	}
	const uint64 FirstIndex = Draw.IndexOffset / IndexStride; // 材質範囲だけを束縛した添字ビューの先頭。
	uint32 Covered = 0; // 元の添字順で確認済みの範囲。
	for ( const FStaticModelMeshlet &Meshlet : Draw.Meshlets )
	{
		if ( Meshlet.FirstIndex != FirstIndex + Covered || Meshlet.NumIndices == 0 || Meshlet.NumIndices % 3 != 0 || Meshlet.NumIndices > Draw.IndexCount - Covered )
		{
			return false;
		}
		if ( bCull && ( !NMath::IsFinite( Meshlet.BoundsCenter[0] ) || !NMath::IsFinite( Meshlet.BoundsCenter[1] ) || !NMath::IsFinite( Meshlet.BoundsCenter[2] ) || !NMath::IsFinite( Meshlet.BoundsRadius ) || Meshlet.BoundsRadius < 0.0f ) )
		{
			return false;
		}
		Covered += Meshlet.NumIndices;
	}
	if ( Covered != Draw.IndexCount )
	{
		return false;
	}
	if ( bCull )
	{
		for ( int32 Column = 0; Column < 4; ++Column )
		{
			for ( int32 Row = 0; Row < 4; ++Row )
			{
				const float32 Value = Draw.MeshletClipMatrix[Row * 4 + Column]; // Forward と同じローカルからクリップへの行列要素。
				if ( !NMath::IsFinite( Value ) )
				{
					return false;
				}
				Batch.ClipColumns[Column][Row] = Value;
			}
		}
	}
	if ( !EnsureSignature() || ( bCull && !EnsureCullPipeline() ) )
	{
		return false;
	}
	// 深度の縮小元と現在の描画範囲・深度範囲が一致する場合だけ、座標をそのまま照合できる。
	if ( bCull && Draw.bCullMeshletsWithDepth && HierarchicalDepth && Viewport && HierarchicalDepth->GetGpuAddress() && MatchesDepthViewport( *HierarchicalDepth, *Viewport ) && HasStableClipCoefficients( Draw.MeshletClipMatrix ) && EnsureDepthCullPipeline() )
	{
		Batch.HierarchicalDepth = HierarchicalDepth->GetGpuAddress();
		Batch.DepthWidth = HierarchicalDepth->Width;
		Batch.DepthHeight = HierarchicalDepth->Height;
	}
	CDX12UploadArena::FAllocation Upload = {}; // GPU が読み終えるまで転送チケットが実体を保持する。
	if ( !UploadArena->Allocate( Ticket, RequiredBytes, UploadAlignment, Upload ) )
	{
		return false;
	}
	UsedUploadBytes += RequiredBytes + UploadAlignment;
	Batch.CommandCount = Count;
	Batch.Arguments = bCull ? CullArguments.Get() : Upload.Resource;
	Batch.ArgumentOffset = bCull ? 0 : Upload.Offset;
	Batch.CullInput = bCull ? Upload.GpuAddress : 0;
	for ( uint32 Order = 0; Order < Count; ++Order )
	{
		const FStaticModelMeshlet &Meshlet = Draw.Meshlets[static_cast<int32>( Order )]; // 元の並びと同じ位置へ書く。
		const uint32 Start = static_cast<uint32>( Meshlet.FirstIndex - FirstIndex ); // 材質範囲の先頭を基準に戻す。
		uint8 *Destination = Upload.CpuAddress + Order * UploadStride; // このまとまりの転送先。
		if ( bCull )
		{
			const FMeshletCullInput Input = { { Meshlet.BoundsCenter[0], Meshlet.BoundsCenter[1], Meshlet.BoundsCenter[2], Meshlet.BoundsRadius }, Start, Meshlet.NumIndices }; // GPU の判定に必要な値だけ渡す。
			FMemory::Memcpy( Destination, &Input, sizeof( Input ) );
			if ( bCone )
			{
				const FMeshletConeInput Cone = { { Meshlet.ConeAxis[0], Meshlet.ConeAxis[1], Meshlet.ConeAxis[2], Meshlet.bHasNormalCone ? Meshlet.ConeMinDot : 0.0f }, Meshlet.MinTriangleDoubleArea }; // 無効な円錐はシェーダーで面の向きを検査しない。
				FMemory::Memcpy( Destination + sizeof( Input ), &Cone, sizeof( Cone ) );
			}
		}
		else
		{
			const D3D12_DRAW_INDEXED_ARGUMENTS Arguments = { Meshlet.NumIndices, 1, Start, 0, 0 }; // カリングなしの比較時は、そのまま全範囲を描く。
			FMemory::Memcpy( Destination, &Arguments, sizeof( Arguments ) );
		}
	}
	Out = Batch;
	return true;
}

void CDX12MeshletDraw::RecordCulling( ID3D12GraphicsCommandList *Commands, const FPrepared &Batch ) const
{
	if ( Batch.CullInput == 0 )
	{
		return;
	}
	FMeshletCullConstants Constants = {}; // 定数を束縛した命令の記録時に値が複写される。
	FMemory::Memcpy( Constants.ClipColumns, Batch.ClipColumns, sizeof( Batch.ClipColumns ) );
	Constants.Settings[0] = Batch.CommandCount;
	Constants.Settings[1] = sizeof( FMeshletCullInput ) + ( Batch.RasterError > 0.0f ? sizeof( FMeshletConeInput ) : 0 );
	FMemory::Memcpy( Constants.Facing, Batch.Facing, sizeof( Batch.Facing ) );
	FMemory::Memcpy( Constants.FacingMagnitude, Batch.FacingMagnitude, sizeof( Batch.FacingMagnitude ) );
	Constants.RasterError = Batch.RasterError;
	Constants.Settings[2] = Batch.DepthWidth;
	Constants.Settings[3] = Batch.DepthHeight;
	TransitionArguments( Commands, Batch.Arguments, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS );
	const bool bDepth = Batch.HierarchicalDepth != 0; // 縮小した深度を読む場合は追加の SRV を束縛する。
	Commands->SetComputeRootSignature( bDepth ? DepthCullRoot.Get() : CullRoot.Get() );
	Commands->SetPipelineState( bDepth ? DepthCullPipeline.Get() : CullPipeline.Get() );
	if ( bDepth )
	{
		Commands->SetComputeRootShaderResourceView( 3, Batch.HierarchicalDepth );
	}
	Commands->SetComputeRootShaderResourceView( 0, Batch.CullInput );
	Commands->SetComputeRootUnorderedAccessView( 1, Batch.Arguments->GetGPUVirtualAddress() );
	Commands->SetComputeRoot32BitConstants( 2, sizeof( Constants ) / sizeof( uint32 ), &Constants, 0 );
	Commands->Dispatch( ( Batch.CommandCount + CullGroupSize - 1 ) / CullGroupSize, 1, 1 );
	TransitionArguments( Commands, Batch.Arguments, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT );
}

void CDX12MeshletDraw::RecordDraw( ID3D12GraphicsCommandList *Commands, const FPrepared &Batch ) const
{
	Commands->ExecuteIndirect( Signature.Get(), Batch.CommandCount, Batch.Arguments, Batch.ArgumentOffset, nullptr, 0 );
	const bool bCull = Batch.CullInput != 0; // GPU が書いた場合だけ、次の利用に備えて状態を戻す。
	if ( bCull )
	{
		TransitionArguments( Commands, Batch.Arguments, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT, D3D12_RESOURCE_STATE_COMMON );
	}
	static const bool bReportStats = NCommandLine::HasFlag( "meshlet-indirect-stats" ); // 実際に間接描画を記録した場合だけ計測する。
	if ( bReportStats )
	{
		LOG( LogDX12, Display, "DX12 meshlet indirect: %u commands, GPU frustum %s, normal cone %s, hierarchical depth %s", Batch.CommandCount, bCull ? "enabled" : "disabled", Batch.RasterError > 0.0f ? "enabled" : "disabled", Batch.HierarchicalDepth ? "enabled" : "disabled" );
	}
}
