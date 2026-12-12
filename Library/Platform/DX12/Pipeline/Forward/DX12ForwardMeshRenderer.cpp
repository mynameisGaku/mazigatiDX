// SPDX-License-Identifier: MIT
#include "DX12ForwardMeshRenderer.h"
#include "Library/Platform/System/BackendSupport.h"
#include "MazigatiEngineShaderSources.generated.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Platform/DX12/DX12Log.h"
#include "Library/Platform/System/WindowsInclude.h"
#include <d3dcompiler.h>
#include <wrl/client.h>

namespace
{
	// 置いておくメッシュの上限（バイト）と、使われないまま置いておく描画の回数。
	constexpr uint64 MaxMeshBytes = 512ull * 1024ull * 1024ull;
	constexpr uint64 IdleDraws = 8192;

	// SkinBones が 0 より大きければ、GPU スキニングの頂点シェーダー（骨の行列を SkinBones 個ぶん持つ）。
	// bSceneLinear なら、標準見た目の 3D の区間で使う版（SCENE_LINEAR_OUTPUT。光を線形の光で計算して、線形の光を書く）。
	// MaxInstances が 0 より大きければ、個体番号から行列を選ぶ頂点シェーダー。
	// ソースは、光の式（LightModel.hlsli）を前に置いた ForwardMesh.hlsl（#line で、エラーの行番号は ForwardMesh.hlsl のまま）。
	bool CompileEntry( const char* Entry, const char* Target, TArray<uint8>& Out, int32 SkinBones = 0, bool bSceneLinear = false, int32 MaxInstances = 0 )
	{
		const FString Source = FString( NEngineShaderSources::DX12_LightModel ) + "\n#line 1\n" + NEngineShaderSources::DX12_ForwardMesh; // 資源管理とシェーダーの式を分離する。
		const FString BoneCount = FString::Printf( "%d", SkinBones );
		const FString InstanceCount = FString::Printf( "%d", MaxInstances ); // HLSL が宣言する行列の個体数。
		D3D_SHADER_MACRO Macros[5] = {};
		int32 NumMacros = 0;
		if ( SkinBones > 0 )
		{
			Macros[NumMacros++] = { "SKINNED", "1" };
			Macros[NumMacros++] = { "MAX_SKIN_BONES", BoneCount.GetData() };
		}
		if ( bSceneLinear )
		{
			Macros[NumMacros++] = { "SCENE_LINEAR_OUTPUT", "1" };
		}
		if ( MaxInstances > 0 )
		{
			Macros[NumMacros++] = { "MAX_FORWARD_INSTANCES", InstanceCount.GetData() };
		}
		Microsoft::WRL::ComPtr<ID3DBlob> Code, Errors;
		const HRESULT Result = D3DCompile( Source.GetData(), static_cast<SIZE_T>( Source.Len() ), "ForwardMesh", Macros, nullptr, Entry, Target, 0, 0, &Code, &Errors );
		if ( FAILED( Result ) || !Code )
		{
			LOG( LogDX12, Error, "CDX12ForwardMeshRenderer: the forward shader '%s' cannot be compiled: %s", Entry, Errors ? static_cast<const char*>( Errors->GetBufferPointer() ) : "unknown error" );
			return false;
		}
		Out.Reset();
		Out.Append( static_cast<const uint8*>( Code->GetBufferPointer() ), static_cast<int32>( Code->GetBufferSize() ) );
		return true;
	}

	bool IsFiniteMatrix( const float32* Values )
	{
		for ( int32 Index = 0; Index < 16; ++Index )
		{
			if ( !NMath::IsFinite( Values[Index] ) )
			{
				return false;
			}
		}
		return true;
	}

	// 個体の定数（b0）。並びは、シェーダーの cbObject と同じ。
	struct FObjectConstants
	{
		float32 Clip[16];
		float32 World[16];
		float32 Normal[16];
		float32 Params[4];
		float32 UvTransform[8]; // HLSLの2つのfloat4と同じ並び。
		float32 Fog[20]; // カメラの奥行きと距離・高さフォグ。
		float32 LightViewProjection[16]; // 影を受けるときの、光のクリップ座標への行列。
		float32 ShadowParams[4]; // 影の絵の幅・高さ・補正の深さ・影を受けるスロットの印。
	};
}

void CDX12ForwardMeshRenderer::Initialize( IGraphicsPipelineResources* InPipelines, IRenderBufferResources* InBuffers, CTextureAssetStore* InTextures )
{
	if ( Pipelines )
	{
		return; // 二重の初期化は、何もしない。
	}
	Pipelines = InPipelines;
	Buffers = InBuffers;
	Textures = InTextures;
}

void CDX12ForwardMeshRenderer::Shutdown()
{
	bLastPipelineValid = false;
	for ( auto& Pair : Meshes )
	{
		ReleaseMesh( Pair.Value );
	}
	Meshes.Reset();
	if ( Pipelines )
	{
		for ( const auto& Pair : PipelineCache )
		{
			if ( Pair.Value.IsValid() )
			{
				Pipelines->ReleaseGraphicsPipeline( Pair.Value );
			}
		}
	}
	PipelineCache.Reset();
	if ( Pipelines )
	{
		for ( const auto& Pair : ScenePipelineCache )
		{
			if ( Pair.Value.IsValid() )
			{
				Pipelines->ReleaseGraphicsPipeline( Pair.Value );
			}
		}
	}
	ScenePipelineCache.Reset();
	for ( TArray<uint8>& Code : ScenePixelCode )
	{
		Code.Reset();
	}
	SceneVertexCode.Reset();
	VertexCode.Reset();
	PixelCode.Reset();
	TexturedPixelCode.Reset();
	ShadowPixelCode.Reset();
	ShadowTexturedPixelCode.Reset();
	DepthVertexCode.Reset();
	DepthPixelCode.Reset();
	for ( int32 Tier = 0; Tier < NumSkinBoneTiers; ++Tier )
	{
		SkinnedVertexCode[Tier].Reset();
		SkinnedDepthVertexCode[Tier].Reset();
		SceneSkinnedVertexCode[Tier].Reset();
		bSceneSkinnedTried[Tier] = false;
		bSceneSkinnedReady[Tier] = false;
		bSkinnedTried[Tier] = false;
		bSkinnedReady[Tier] = false;
		bSkinnedDepthTried[Tier] = false;
		bSkinnedDepthReady[Tier] = false;
	}
	for ( int32 Tier = 0; Tier < NumInstanceTiers; ++Tier )
	{
		InstancedVertexCode[Tier].Reset();
		SceneInstancedVertexCode[Tier].Reset();
		bInstancedTried[Tier] = false;
		bSceneInstancedTried[Tier] = false;
	}
	bShadersTried = false;
	bShadersReady = false;
	TotalBytes = 0;
	Pipelines = nullptr;
	Buffers = nullptr;
	Textures = nullptr;
}

bool CDX12ForwardMeshRenderer::BuildShaders()
{
	if ( !bShadersTried )
	{
		bShadersTried = true;
		bShadersReady = CompileEntry( "ForwardVS", "vs_5_0", VertexCode ) && CompileEntry( "ForwardPS", "ps_5_0", PixelCode ) && CompileEntry( "ForwardTexturedPS", "ps_5_0", TexturedPixelCode )
			&& CompileEntry( "ForwardShadowPS", "ps_5_0", ShadowPixelCode ) && CompileEntry( "ForwardShadowTexturedPS", "ps_5_0", ShadowTexturedPixelCode )
			&& CompileEntry( "ForwardDepthVS", "vs_5_0", DepthVertexCode ) && CompileEntry( "ForwardDepthPS", "ps_5_0", DepthPixelCode );
		// 標準見た目の 3D の区間で使う版（同じ入り口を、SCENE_LINEAR_OUTPUT つきでコンパイルする。頂点シェーダーも、光を線形の光で計算する版）。
		// 作れなければ、その描画は区間を閉じて、従来の版で描く
		const char* SceneEntries[4] = { "ForwardPS", "ForwardTexturedPS", "ForwardShadowPS", "ForwardShadowTexturedPS" };
		const bool bSceneVertex = bShadersReady && bSceneLinear && CompileEntry( "ForwardVS", "vs_5_0", SceneVertexCode, 0, true );
		for ( int32 Index = 0; Index < 4 && bSceneVertex; ++Index )
		{
			if ( !CompileEntry( SceneEntries[Index], "ps_5_0", ScenePixelCode[Index], 0, true ) )
			{
				ScenePixelCode[Index].Reset();
			}
		}
	}
	return bShadersReady;
}

bool CDX12ForwardMeshRenderer::BuildInstancedShader( int32 Tier, bool bLinear )
{
	const int32 Index = Tier - 1; // 個体上限が 2 個の版から数える。
	TArray<uint8>& Code = bLinear ? SceneInstancedVertexCode[Index] : InstancedVertexCode[Index]; // 今回必要な色空間の版。
	bool& bTried = bLinear ? bSceneInstancedTried[Index] : bInstancedTried[Index]; // 失敗も覚え、描画のたびにコンパイルしない。
	if ( !bTried )
	{
		bTried = true;
		CompileEntry( "ForwardVS", "vs_5_0", Code, 0, bLinear, 1 << Tier );
	}
	return !Code.IsEmpty();
}

int32 CDX12ForwardMeshRenderer::GetSkinBoneTier( int32 NumBones )
{
	return NumBones >= 1 && NumBones <= MaxStaticModelSkinBones ? ( NumBones + SkinBoneTierSize - 1 ) / SkinBoneTierSize : 0;
}

// GPU スキニングの頂点シェーダー（段階ごと。色の描画用と、影の絵用）を、初めて使うときに作る。
bool CDX12ForwardMeshRenderer::BuildSkinnedShader( int32 Tier, bool bDepth )
{
	if ( Tier < 1 || Tier > NumSkinBoneTiers )
	{
		return false;
	}
	const int32 Index = Tier - 1;
	bool& bTried = bDepth ? bSkinnedDepthTried[Index] : bSkinnedTried[Index];
	bool& bReady = bDepth ? bSkinnedDepthReady[Index] : bSkinnedReady[Index];
	if ( !bTried )
	{
		bTried = true;
		bReady = bDepth ? CompileEntry( "ForwardDepthVS", "vs_5_0", SkinnedDepthVertexCode[Index], Tier * SkinBoneTierSize ) : CompileEntry( "ForwardVS", "vs_5_0", SkinnedVertexCode[Index], Tier * SkinBoneTierSize );
	}
	return bReady;
}

// GPU スキニングの頂点シェーダーの、標準見た目の 3D の区間の版を、初めて使うときに作る。作れなければ空のまま（その描画は、区間を閉じて従来の版で描く）。
const TArray<uint8>& CDX12ForwardMeshRenderer::GetSceneSkinnedVertexCode( int32 Tier )
{
	static const TArray<uint8> Empty;
	if ( Tier < 1 || Tier > NumSkinBoneTiers || !bSceneLinear )
	{
		return Empty;
	}
	const int32 Index = Tier - 1;
	if ( !bSceneSkinnedTried[Index] )
	{
		bSceneSkinnedTried[Index] = true;
		bSceneSkinnedReady[Index] = CompileEntry( "ForwardVS", "vs_5_0", SceneSkinnedVertexCode[Index], Tier * SkinBoneTierSize, true );
	}
	return bSceneSkinnedReady[Index] ? SceneSkinnedVertexCode[Index] : Empty;
}

void CDX12ForwardMeshRenderer::ReleaseMesh( FMesh& Mesh )
{
	if ( Buffers )
	{
		if ( Mesh.Vertices.IsValid() )
		{
			Buffers->ReleaseBuffer( Mesh.Vertices );
		}
		if ( Mesh.Indices.IsValid() )
		{
			Buffers->ReleaseBuffer( Mesh.Indices );
		}
		if ( Mesh.Skin.IsValid() )
		{
			Buffers->ReleaseBuffer( Mesh.Skin );
		}
	}
	TotalBytes -= NMath::Min( TotalBytes, Mesh.Bytes );
	Mesh = FMesh();
}

void CDX12ForwardMeshRenderer::Purge( uint64 Keep )
{
	TArray<uint64> Remove;
	for ( const auto& Pair : Meshes )
	{
		if ( Pair.Key != Keep && Clock - Pair.Value.LastUsed > IdleDraws )
		{
			Remove.Add( Pair.Key );
		}
	}
	// 期限切れの解放を先に反映してから、上限の超過を判定する。
	for ( const uint64 Key : Remove )
	{
		if ( FMesh* Mesh = Meshes.Find( Key ) )
		{
			ReleaseMesh( *Mesh );
			Meshes.Remove( Key );
		}
	}
	Remove.Reset();
	while ( TotalBytes > MaxMeshBytes ) // 上限を超えたら、使っていないものから先に手放す（描いているメッシュは、残す）。
	{
		uint64 Oldest = 0;
		uint64 OldestUsed = TNumericLimits<uint64>::Max();
		for ( const auto& Pair : Meshes )
		{
			if ( Pair.Key != Keep && !Remove.Contains( Pair.Key ) && Pair.Value.LastUsed < OldestUsed )
			{
				Oldest = Pair.Key;
				OldestUsed = Pair.Value.LastUsed;
			}
		}
		if ( OldestUsed == TNumericLimits<uint64>::Max() )
		{
			break;
		}
		Remove.Add( Oldest );
		TotalBytes -= NMath::Min( TotalBytes, Meshes[Oldest].Bytes );
		Meshes[Oldest].Bytes = 0;
	}
	for ( const uint64 Key : Remove )
	{
		if ( FMesh* Mesh = Meshes.Find( Key ) )
		{
			ReleaseMesh( *Mesh );
			Meshes.Remove( Key );
		}
	}
}

const CDX12ForwardMeshRenderer::FMesh* CDX12ForwardMeshRenderer::AcquireMesh( const FForwardMeshDraw& Draw )
{
	if ( FMesh* Found = Meshes.Find( Draw.MeshKey ) )
	{
		if ( Found->Version == Draw.MeshVersion && Found->NumVertices == Draw.NumVertices && Found->NumIndices == Draw.NumIndices && Found->Skin.IsValid() == ( Draw.SkinVertices != nullptr ) && Found->NumBones == Draw.NumBones )
		{
			Found->LastUsed = Clock;
			return Found;
		}
		ReleaseMesh( *Found ); // 中身が変わった。置き直す。
		Meshes.Remove( Draw.MeshKey );
	}
	for ( int32 Index = 0; Index < Draw.NumIndices; ++Index ) // 置く前に、全部の添字が、頂点の中にあることを確かめる（置くときだけ）。
	{
		if ( Draw.Indices[Index] >= static_cast<uint32>( Draw.NumVertices ) )
		{
			return nullptr;
		}
	}
	FMesh Mesh;
	Mesh.Vertices = Buffers->CreateBuffer( TArrayView<const uint8>( reinterpret_cast<const uint8*>( Draw.Vertices ), static_cast<int32>( static_cast<usize>( Draw.NumVertices ) * sizeof( FDrawVertex3D ) ) ), ERenderBufferShaderAccess::None );
	Mesh.Indices = Buffers->CreateBuffer( TArrayView<const uint8>( reinterpret_cast<const uint8*>( Draw.Indices ), static_cast<int32>( static_cast<usize>( Draw.NumIndices ) * sizeof( uint32 ) ) ), ERenderBufferShaderAccess::None );
	if ( Draw.SkinVertices )
	{
		for ( int32 Index = 0; Index < Draw.NumVertices; ++Index ) // 置く前に、全部の骨の番号が、骨の行列の中にあることを確かめる。
		{
			for ( int32 Slot = 0; Slot < 4; ++Slot )
			{
				if ( Draw.SkinVertices[Index].Bones[Slot] >= Draw.NumBones || !NMath::IsFinite( Draw.SkinVertices[Index].Weights[Slot] ) )
				{
					ReleaseMesh( Mesh );
					return nullptr;
				}
			}
		}
		Mesh.Skin = Buffers->CreateBuffer( TArrayView<const uint8>( reinterpret_cast<const uint8*>( Draw.SkinVertices ), static_cast<int32>( static_cast<usize>( Draw.NumVertices ) * sizeof( FStaticModelSkinVertex ) ) ), ERenderBufferShaderAccess::Read );
		Mesh.NumBones = Draw.NumBones;
	}
	if ( !Mesh.Vertices.IsValid() || !Mesh.Indices.IsValid() || ( Draw.SkinVertices && !Mesh.Skin.IsValid() ) )
	{
		ReleaseMesh( Mesh );
		return nullptr;
	}
	Mesh.Version = Draw.MeshVersion;
	Mesh.NumVertices = Draw.NumVertices;
	Mesh.NumIndices = Draw.NumIndices;
	Mesh.Bytes = static_cast<uint64>( Draw.NumVertices ) * sizeof( FDrawVertex3D ) + static_cast<uint64>( Draw.NumIndices ) * sizeof( uint32 );
	if ( Draw.SkinVertices )
	{
		Mesh.Bytes += static_cast<uint64>( Draw.NumVertices ) * sizeof( FStaticModelSkinVertex );
	}
	Mesh.LastUsed = Clock;
	TotalBytes += Mesh.Bytes;
	Meshes.Add( Draw.MeshKey, Mesh );
	Purge( Draw.MeshKey );
	return Meshes.Find( Draw.MeshKey );
}

FGraphicsPipelineHandle CDX12ForwardMeshRenderer::GetPipeline( const FForwardMeshDraw& Draw, bool bTextured, bool bReceive, ERenderTargetColorFormat TargetFormat, EComputeTextureFormat TextureFormat, FGraphicsPipelineHandle& OutScene, int32 InstanceTier )
{
	OutScene = FGraphicsPipelineHandle();
	const FGeometryDrawState& State = Draw.State;
	const FGeometryCustomBlend& Custom = State.CustomBlend;
	const bool bCustom = State.bAlphaBlend && State.Blend == EGeometryBlend::Custom; // 自分で決めた係数のときだけ、係数も鍵に入れる。
	const int32 Inputs[NumPipelineInputs] = { Draw.bDepthOnly ? 2 : ( bReceive ? 1 : 0 ), bTextured ? 1 : 0, static_cast<int32>( TargetFormat ), static_cast<int32>( TextureFormat ), State.bTestDepth ? 1 : 0, State.bWriteDepth ? 1 : 0,
		static_cast<int32>( State.Compare ), static_cast<int32>( State.Culling ), State.bAlphaBlend ? 1 : 0, State.bAlphaBlend ? static_cast<int32>( State.Blend ) : 0, static_cast<int32>( State.AddressU ), State.bLinearFilter ? 1 : 0,
		bCustom ? static_cast<int32>( Custom.SrcColor ) : 0, bCustom ? static_cast<int32>( Custom.DestColor ) : 0, bCustom ? static_cast<int32>( Custom.ColorOp ) : 0, bCustom ? static_cast<int32>( Custom.SrcAlpha ) : 0, bCustom ? static_cast<int32>( Custom.DestAlpha ) : 0,
		bCustom ? static_cast<int32>( Custom.AlphaOp ) : 0, Draw.SkinVertices ? GetSkinBoneTier( Draw.NumBones ) : 0, InstanceTier };
	// 直前の描画と、入力がすべて同じなら、鍵の文字列を作らずに、前回の答えを返す（同じ状態の描画が、続くことが多い）。
	if ( bLastPipelineValid )
	{
		bool bSame = true;
		for ( int32 Index = 0; Index < NumPipelineInputs && bSame; ++Index )
		{
			bSame = LastPipelineInputs[Index] == Inputs[Index];
		}
		if ( bSame )
		{
			OutScene = LastSceneHandle;
			return LastPipelineHandle;
		}
	}
	const auto Remember = [&]( FGraphicsPipelineHandle Handle, FGraphicsPipelineHandle SceneHandle )
	{
		for ( int32 Index = 0; Index < NumPipelineInputs; ++Index )
		{
			LastPipelineInputs[Index] = Inputs[Index];
		}
		LastPipelineHandle = Handle;
		LastSceneHandle = SceneHandle;
		bLastPipelineValid = true;
		OutScene = SceneHandle;
		return Handle;
	};
	const FString Key = FString::Printf( "%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d,%d,%d,%d,%d,%d|%d|%d", Inputs[0], Inputs[1], Inputs[2], Inputs[3], Inputs[4], Inputs[5], Inputs[6], Inputs[7], Inputs[8], Inputs[9], Inputs[10], Inputs[11], Inputs[12], Inputs[13], Inputs[14], Inputs[15], Inputs[16], Inputs[17], Inputs[18], Inputs[19] );
	if ( const FGraphicsPipelineHandle* Found = PipelineCache.Find( Key ) )
	{
		const FGraphicsPipelineHandle* FoundScene = ScenePipelineCache.Find( Key );
		return Remember( *Found, FoundScene ? *FoundScene : FGraphicsPipelineHandle() ); // 作れなかった組み合わせは、無効なまま覚えて、毎回作り直さない。
	}
	// 頂点の並びは FDrawVertex3D（48 バイト）。
	const FGraphicsInputElement Elements[5] = {
		{ "POSITION", 0, EGraphicsVertexAttributeFormat::Float3, 0 },
		{ "NORMAL", 0, EGraphicsVertexAttributeFormat::Float3, 12 },
		{ "COLOR", 0, EGraphicsVertexAttributeFormat::UByte4Norm, 24 },
		{ "COLOR", 1, EGraphicsVertexAttributeFormat::UByte4Norm, 28 },
		{ "TEXCOORD", 0, EGraphicsVertexAttributeFormat::Float2, 32 },
	};
	FGraphicsBufferSlot BufferSlots[4];
	BufferSlots[0].Binding = 0;
	BufferSlots[0].Layout = EGraphicsBufferLayout::Constant;
	BufferSlots[1].Binding = 6;
	BufferSlots[1].Layout = EGraphicsBufferLayout::Constant;
	int32 NumBufferSlots = Draw.bDepthOnly ? 1 : 2; // 深度だけの描画は、個体の定数（b0）だけを使う（宣言した枠は、すべて使われている必要がある）。
	const int32 SkinTier = Draw.SkinVertices ? GetSkinBoneTier( Draw.NumBones ) : 0; // 骨の行列の定数の大きさの段階。
	const bool bSkinned = SkinTier > 0;
	if ( Draw.SkinVertices && ( !bSkinned || !BuildSkinnedShader( SkinTier, Draw.bDepthOnly ) ) )
	{
		return FGraphicsPipelineHandle();
	}
	if ( bSkinned ) // GPU スキニング: 骨の行列（定数 b1。個体の定数の続き）と、頂点ごとの骨と重み（構造化バッファ t2）。
	{
		BufferSlots[NumBufferSlots].Binding = 1;
		BufferSlots[NumBufferSlots].Layout = EGraphicsBufferLayout::Constant;
		++NumBufferSlots;
		BufferSlots[NumBufferSlots].Binding = 2;
		BufferSlots[NumBufferSlots].Layout = EGraphicsBufferLayout::Structured;
		BufferSlots[NumBufferSlots].ElementStride = sizeof( FStaticModelSkinVertex );
		++NumBufferSlots;
	}
	const bool bInstanced = InstanceTier > 0; // 同じメッシュを、個体番号で行列を替えながら描く版。
	if ( bInstanced )
	{
		if ( !BuildInstancedShader( InstanceTier, false ) || ( bSceneLinear && !BuildInstancedShader( InstanceTier, true ) ) )
		{
			return FGraphicsPipelineHandle();
		}
		BufferSlots[NumBufferSlots].Binding = 7;
		BufferSlots[NumBufferSlots].Layout = EGraphicsBufferLayout::Constant;
		++NumBufferSlots;
	}
	FGraphicsTextureSlot TextureSlots[2]; // 画像（t0）と、影の絵（t1）。ある分だけ、この順に並べる。
	int32 NumTextureSlots = 0;
	if ( bTextured )
	{
		TextureSlots[NumTextureSlots].Binding = 0;
		TextureSlots[NumTextureSlots].Format = TextureFormat;
		++NumTextureSlots;
	}
	if ( bReceive )
	{
		TextureSlots[NumTextureSlots].Binding = 1;
		TextureSlots[NumTextureSlots].Format = EComputeTextureFormat::R32Float;
		++NumTextureSlots;
	}
	const TArray<uint8>& Pixel = Draw.bDepthOnly ? DepthPixelCode : bReceive ? ( bTextured ? ShadowTexturedPixelCode : ShadowPixelCode ) : ( bTextured ? TexturedPixelCode : PixelCode );
	const TArray<uint8>& RigidVertex = bInstanced ? InstancedVertexCode[InstanceTier - 1] : VertexCode; // 骨のない通常描画の頂点シェーダー。
	const TArray<uint8>& Vertex = Draw.bDepthOnly ? ( bSkinned ? SkinnedDepthVertexCode[SkinTier - 1] : DepthVertexCode ) : ( bSkinned ? SkinnedVertexCode[SkinTier - 1] : RigidVertex );
	FGraphicsPipelineDesc Desc;
	Desc.VertexShaderBytecode = TArrayView<const uint8>( Vertex.GetData(), Vertex.Num() );
	Desc.PixelShaderBytecode = TArrayView<const uint8>( Pixel.GetData(), Pixel.Num() );
	Desc.VertexStride = sizeof( FDrawVertex3D );
	Desc.InputElements = TArrayView<const FGraphicsInputElement>( Elements, 5 );
	Desc.BufferSlots = TArrayView<const FGraphicsBufferSlot>( BufferSlots, NumBufferSlots );
	Desc.TextureSlots = NumTextureSlots > 0 ? TArrayView<const FGraphicsTextureSlot>( TextureSlots, NumTextureSlots ) : TArrayView<const FGraphicsTextureSlot>();
	Desc.NumRenderTargets = 1;
	Desc.RenderTargetFormats[0] = TargetFormat;
	Desc.DepthFormat = EGraphicsDepthFormat::D32Float;
	Desc.Topology = EGeometryTopology::Triangles;
	Desc.DepthCompare = State.Compare;
	Desc.Culling = State.Culling;
	Desc.SamplerAddress = State.AddressU;
	Desc.bDepthTest = State.bTestDepth;
	Desc.bDepthWrite = State.bTestDepth && State.bWriteDepth;
	Desc.bAlphaBlend = State.bAlphaBlend;
	Desc.Blend = State.Blend;
	Desc.CustomBlend = State.CustomBlend;
	Desc.bLinearSampler = State.bLinearFilter;
	// HDR 描画先へ直接書くときも線形の光を使う。アルファには通常の合成を適用する。
	const TArray<uint8>& ScenePixel = ScenePixelCode[( bReceive ? 2 : 0 ) + ( bTextured ? 1 : 0 )];
	const TArray<uint8>& SceneRigidVertex = bInstanced ? SceneInstancedVertexCode[InstanceTier - 1] : SceneVertexCode; // 線形の光を使う、骨のない描画の頂点シェーダー。
	const TArray<uint8>& SceneVertex = bSkinned ? GetSceneSkinnedVertexCode( SkinTier ) : SceneRigidVertex;
	const bool bHasLinearShaders = bSceneLinear && !Draw.bDepthOnly && !ScenePixel.IsEmpty() && !SceneVertex.IsEmpty();
	if ( bHasLinearShaders && TargetFormat == ERenderTargetColorFormat::RGBA16F )
	{
		Desc.VertexShaderBytecode = TArrayView<const uint8>( SceneVertex.GetData(), SceneVertex.Num() );
		Desc.PixelShaderBytecode = TArrayView<const uint8>( ScenePixel.GetData(), ScenePixel.Num() );
	}
	const FGraphicsPipelineHandle Handle = Pipelines->CreateGraphicsPipeline( Desc );
	if ( !Handle.IsValid() )
	{
		LOG( LogDX12, Warning, "CDX12ForwardMeshRenderer: the forward pipeline cannot be created" );
	}
	PipelineCache.Add( Key, Handle );
	// 標準見た目の 3D の区間で使う版（Docs/R7_COLOR_SPACE.md）: 色を描く描画で、描画先が RGBA8 のとき。深度だけの描画には作らない
	FGraphicsPipelineHandle SceneHandle;
	if ( Handle.IsValid() && bHasLinearShaders && TargetFormat == ERenderTargetColorFormat::RGBA8 )
	{
		FGraphicsPipelineDesc SceneDesc = Desc;
		SceneDesc.VertexShaderBytecode = TArrayView<const uint8>( SceneVertex.GetData(), SceneVertex.Num() );
		SceneDesc.PixelShaderBytecode = TArrayView<const uint8>( ScenePixel.GetData(), ScenePixel.Num() );
		SceneDesc.RenderTargetFormats[0] = ERenderTargetColorFormat::RGBA16F;
		SceneDesc.bSceneLinear = true;
		SceneHandle = Pipelines->CreateGraphicsPipeline( SceneDesc );
		if ( SceneHandle.IsValid() )
		{
			ScenePipelineCache.Add( Key, SceneHandle );
		}
		else
		{
			LOG( LogDX12, Warning, "CDX12ForwardMeshRenderer: the scene-linear forward pipeline cannot be created, so the mesh closes the 3D part of the standard look" );
		}
	}
	return Remember( Handle, SceneHandle );
}

bool CDX12ForwardMeshRenderer::Draw( const FForwardMeshDraw& Draw, IRenderGeometry3D& Geometry )
{
	return DrawInternal( Draw, Geometry, nullptr, 1, 0 );
}

bool CDX12ForwardMeshRenderer::IsTextureOpaque( int32 Texture ) const
{
	FTextureDrawView View; // GPU 資源の現在の版に対応する確認だけを使う。
	return Texture >= 0 && Textures && Textures->GetTextureDrawView( Texture, View ) && View.Binding != 0 && View.bFullyOpaque;
}

bool CDX12ForwardMeshRenderer::DrawInstances( const FForwardMeshDraw& Draw, TArrayView<const FForwardMeshInstance> Instances, IRenderGeometry3D& Geometry )
{
	const int32 NumInstances = Instances.Num(); // ハードウェアに描かせる個体数。
	const FGeometryDrawState& State = Draw.State; // 個体全体が共有する深度、面、合成の条件。
	if ( !Instances.GetData() || NumInstances < 2 || NumInstances > FForwardMeshInstance::MaxInstances || Draw.bTransient || Draw.bDepthOnly || Draw.SkinVertices || Draw.ShadowMap >= 0 || Draw.AlphaScale != 1.0f || !State.bTestDepth || !State.bWriteDepth || ( State.Compare != EGeometryCompare::Less && State.Compare != EGeometryCompare::LessEqual ) )
	{
		return false; // 登録済みの不透明範囲だけをまとめる。失敗時は呼び出し側が順番に描く。
	}
	// 画像付きの通常描画と同じアルファ合成を使う。透明な境界色と更新後の画像もここで確かめる。
	const bool bOpaqueDraw = Draw.Texture < 0 ? !State.bAlphaBlend : State.bAlphaBlend && State.Blend == EGeometryBlend::Alpha && State.AddressU != EGeometryTextureAddress::Border && State.AddressV != EGeometryTextureAddress::Border && IsTextureOpaque( Draw.Texture );
	if ( !bOpaqueDraw )
	{
		return false;
	}
	for ( const FForwardMeshInstance& Instance : Instances )
	{
		if ( !IsFiniteMatrix( Instance.ClipMatrix ) || !IsFiniteMatrix( Instance.World ) || !IsFiniteMatrix( Instance.NormalMatrix ) )
		{
			return false;
		}
	}
	int32 Tier = 1; // 個体数が収まる最小の段階（上限は 2 の Tier 乗）。
	while ( ( 1 << Tier ) < NumInstances )
	{
		++Tier;
	}
	const int32 Capacity = 1 << Tier; // この版の定数バッファが持てる個体の数。
	if ( Capacity == NumInstances )
	{
		return DrawInternal( Draw, Geometry, Instances.GetData(), NumInstances, Tier );
	}
	FForwardMeshInstance Padded[FForwardMeshInstance::MaxInstances]; // 宣言した個体数の末尾まで、転送できる領域。
	FMemory::Memcpy( Padded, Instances.GetData(), sizeof( FForwardMeshInstance ) * NumInstances );
	FMemory::Memzero( Padded + NumInstances, sizeof( FForwardMeshInstance ) * ( Capacity - NumInstances ) );
	return DrawInternal( Draw, Geometry, Padded, NumInstances, Tier );
}

bool CDX12ForwardMeshRenderer::DrawInternal( const FForwardMeshDraw& Draw, IRenderGeometry3D& Geometry, const FForwardMeshInstance* Instances, int32 NumInstances, int32 InstanceTier )
{
	const FGeometryDrawState& State = Draw.State;
	const int32 VertexLimit = static_cast<int32>( Draw.bTransient ? NGraphicsPipelineLimits::MaxTransientVertices : NGraphicsPipelineLimits::MaxRegisteredVertices ); // 登録しない描画は、小さく抑える。
	const int32 IndexLimit = static_cast<int32>( Draw.bTransient ? NGraphicsPipelineLimits::MaxTransientIndices : NGraphicsPipelineLimits::MaxRegisteredIndices );
	if ( !Pipelines || !Buffers || !Textures || ( !Draw.bTransient && Draw.MeshKey == 0 ) || !Draw.Vertices || ( !Draw.Indices && !Draw.bTransient ) || Draw.NumVertices <= 0 || Draw.NumVertices > VertexLimit || Draw.NumIndices <= 0 || Draw.NumIndices % 3 != 0
		|| Draw.FirstIndex < 0 || Draw.IndexCount <= 0 || Draw.IndexCount > IndexLimit || Draw.IndexCount % 3 != 0 || Draw.FirstIndex % 3 != 0 || static_cast<int64>( Draw.FirstIndex ) + Draw.IndexCount > Draw.NumIndices )
	{
		return false;
	}
	if ( State.Mask.IsActive() || State.MaxAnisotropy > 1 || State.DepthBias != 0 || State.AddressU != State.AddressV || State.Topology != EGeometryTopology::Triangles
		|| ( State.bAlphaBlend && ( State.Blend == EGeometryBlend::Invert || State.Blend == EGeometryBlend::MultiplyAlpha ) ) )
	{
		return false; // この経路で表せない状態（呼び出し側が、CPU の経路で描く）。
	}
	const bool bSkinnedDraw = Draw.SkinVertices != nullptr;
	if ( bSkinnedDraw && ( Draw.bTransient || !Draw.BoneMatrices || Draw.NumBones <= 0 || Draw.NumBones > MaxStaticModelSkinBones ) )
	{
		return false; // GPU スキニングは、登録するメッシュだけ（骨の行列が要る）。
	}
	for ( int32 Index = 0; bSkinnedDraw && Index < Draw.NumBones * 12; ++Index )
	{
		if ( !NMath::IsFinite( Draw.BoneMatrices[Index] ) )
		{
			return false;
		}
	}
	if ( !IsFiniteMatrix( Draw.ClipMatrix ) || !IsFiniteMatrix( Draw.World ) || !IsFiniteMatrix( Draw.NormalMatrix ) || !NMath::IsFinite( Draw.AlphaScale ) )
	{
		return false;
	}
	for ( const float32 Value : Draw.Fog )
	{
		if ( !NMath::IsFinite( Value ) )
		{
			return false;
		}
	}
	for ( const int32 Offset : { 7, 15 } )
	{
		const float32 Mode = Draw.Fog[Offset]; // 命令で定義された4つの方式だけ受け付ける。
		if ( Mode != 0.0f && Mode != 1.0f && Mode != 2.0f && Mode != 3.0f )
		{
			return false;
		}
	}
	for ( const float32 Value : Draw.UvTransform )
	{
		if ( !NMath::IsFinite( Value ) )
		{
			return false;
		}
	}
	const bool bDepth = Draw.bDepthOnly; // 影の絵へ、光から見た深度だけを書く。
	if ( bDepth && Geometry.GetColorFormat() != ERenderTargetColorFormat::R32Float )
	{
		return false; // 影の絵（R32Float）以外へは、深度を書けない（呼び出し側が、CPU の経路で描く）。
	}
	const bool bReceive = !bDepth && Draw.ShadowMap >= 0 && Draw.bLit; // 影を受ける（光を計算する描画だけ）。
	if ( bReceive )
	{
		if ( !IsFiniteMatrix( Draw.LightViewProjection ) || !NMath::IsFinite( Draw.ShadowParams[2] ) || !( Draw.ShadowParams[0] >= 1.0f ) || !( Draw.ShadowParams[1] >= 1.0f ) || Draw.ShadowMask == 0 )
		{
			return false;
		}
	}
	for ( int32 Index = 0; Index < FForwardMeshDraw::NumLightFloats; ++Index )
	{
		if ( !NMath::IsFinite( Draw.Lighting[Index] ) )
		{
			return false;
		}
	}
	if ( !Draw.Indices && ( Draw.FirstIndex != 0 || Draw.IndexCount != Draw.NumVertices || Draw.NumIndices != Draw.NumVertices ) )
	{
		return false; // 添字なしは頂点全体を順番に描く場合だけ。
	}
	// 登録しない描画は、毎回、中身が違うので、毎回、全部の添字を確かめる。登録するメッシュは、置くとき（AcquireMesh）に 1 回だけ確かめる（鍵と版が同じなら、中身は同じ。描くたびに、メッシュ全体の添字を調べ直すと、描画の数に比例して、ゲームスレッドが食われる）。
	for ( int32 Index = 0; Draw.bTransient && Draw.Indices && Index < Draw.NumIndices; ++Index )
	{
		if ( Draw.Indices[Index] >= static_cast<uint32>( Draw.NumVertices ) )
		{
			return false;
		}
	}
	if ( !BuildShaders() )
	{
		return false;
	}
	FTextureResourceHandle SlotTextures[2]; // 画像（あれば）→ 影の絵（あれば）の順。パイプラインの画像の枠と同じ並び。
	int32 NumSlotTextures = 0;
	EComputeTextureFormat TextureFormat = EComputeTextureFormat::RGBA8;
	const bool bTextured = !bDepth && Draw.Texture >= 0;
	if ( bTextured )
	{
		if ( !Textures->GetResource( Draw.Texture, SlotTextures[NumSlotTextures] ) || !Textures->GetShaderFormat( Draw.Texture, TextureFormat ) )
		{
			return false;
		}
		++NumSlotTextures;
	}
	if ( bReceive )
	{
		EComputeTextureFormat ShadowFormat = EComputeTextureFormat::RGBA8;
		if ( !Textures->GetResource( Draw.ShadowMap, SlotTextures[NumSlotTextures] ) || !Textures->GetShaderFormat( Draw.ShadowMap, ShadowFormat ) || ShadowFormat != EComputeTextureFormat::R32Float )
		{
			return false;
		}
		++NumSlotTextures;
	}
	++Clock;
	FGraphicsPipelineHandle ScenePipeline; // 標準見た目の 3D の区間で使う版（無ければ無効）
	const ERenderTargetColorFormat TargetFormat = Geometry.GetColorFormat(); // 通常版と線形の光を使う版を選ぶ描画先の形式。
	const FGraphicsPipelineHandle Pipeline = GetPipeline( Draw, bTextured, bReceive, TargetFormat, TextureFormat, ScenePipeline, InstanceTier );
	if ( !Pipeline.IsValid() || ( InstanceTier > 0 && bSceneLinear && TargetFormat == ERenderTargetColorFormat::RGBA8 && !ScenePipeline.IsValid() ) )
	{
		return false;
	}
	const FMesh* Mesh = Draw.bTransient ? nullptr : AcquireMesh( Draw );
	if ( !Draw.bTransient && !Mesh )
	{
		return false;
	}
	if ( bSkinnedDraw && ( !Mesh->Skin.IsValid() || Mesh->NumBones != Draw.NumBones ) )
	{
		return false; // 置いてあるメッシュの骨の数と、いまの骨の行列の数が違う（骨の番号の範囲を保証できない）。
	}
	FObjectConstants Object;
	FMemory::Memcpy( Object.Clip, Draw.ClipMatrix, sizeof( Object.Clip ) );
	FMemory::Memcpy( Object.World, Draw.World, sizeof( Object.World ) );
	FMemory::Memcpy( Object.Normal, Draw.NormalMatrix, sizeof( Object.Normal ) );
	FMemory::Memcpy( Object.UvTransform, Draw.UvTransform, sizeof( Object.UvTransform ) );
	Object.Params[0] = Draw.bLit ? 1.0f : 0.0f;
	Object.Params[1] = Draw.AlphaScale;
	Object.Params[2] = Draw.bPixelLighting && Draw.bLit && Draw.Fog[7] == 0 && Draw.Fog[15] == 0 ? 1.0f : 0.0f;
	Object.Params[3] = bTextured ? 1.0f : 0.0f;
	FMemory::Memcpy( Object.Fog, Draw.Fog, sizeof( Object.Fog ) );
	FMemory::Memcpy( Object.LightViewProjection, Draw.LightViewProjection, sizeof( Object.LightViewProjection ) );
	Object.ShadowParams[0] = bReceive ? Draw.ShadowParams[0] : 0.0f;
	Object.ShadowParams[1] = bReceive ? Draw.ShadowParams[1] : 0.0f;
	Object.ShadowParams[2] = bReceive ? Draw.ShadowParams[2] : 0.0f;
	Object.ShadowParams[3] = bReceive ? static_cast<float32>( Draw.ShadowMask ) : 0.0f;
	FGraphicsConstantBytes Constants[3]; // 共通（b0）→ 光（b6）→ 骨の行列（b1）または個体の行列（b7）。深度だけの描画では光を使わない。
	int32 NumConstants = 0;
	Constants[NumConstants].Data = reinterpret_cast<const uint8*>( &Object );
	Constants[NumConstants].Size = sizeof( Object );
	++NumConstants;
	if ( !bDepth )
	{
		Constants[NumConstants].Data = reinterpret_cast<const uint8*>( Draw.Lighting );
		Constants[NumConstants].Size = sizeof( Draw.Lighting );
		++NumConstants;
	}
	if ( bSkinnedDraw )
	{
		const int32 PaletteFloats = 12 * GetSkinBoneTier( Draw.NumBones ) * SkinBoneTierSize; // シェーダーが読む、段階にそろえた要素数。
		const uint32 SourceBytes = static_cast<uint32>( sizeof( float32 ) * 12 * Draw.NumBones ); // いまの姿勢が保持する行列のバイト数。
		FGraphicsConstantBytes& Palette = Constants[NumConstants++]; // 骨の行列のスロット（b1）。
		Palette.Size = static_cast<uint32>( sizeof( float32 ) * PaletteFloats );
		if ( bSharedSkinPalettes && Draw.BoneMatricesOwner.Get() == Draw.BoneMatrices && Draw.BoneMatricesOwner.GetSharedReferenceCount() > 0 )
		{
			Palette.Data = reinterpret_cast<const uint8*>( Draw.BoneMatrices );
			Palette.SourceSize = SourceBytes;
			Palette.Owner = TSharedPtr<const uint8>( Draw.BoneMatricesOwner, Palette.Data );
		}
		else
		{
			if ( PaletteScratch.Num() < 12 * MaxStaticModelSkinBones )
			{
				PaletteScratch.SetNum( 12 * MaxStaticModelSkinBones, 0.0f );
			}
			FMemory::Memcpy( PaletteScratch.GetData(), Draw.BoneMatrices, SourceBytes );
			FMemory::Memzero( PaletteScratch.GetData() + 12 * Draw.NumBones, Palette.Size - SourceBytes );
			Palette.Data = reinterpret_cast<const uint8*>( PaletteScratch.GetData() );
		}
	}
	if ( InstanceTier > 0 )
	{
		Constants[NumConstants].Data = reinterpret_cast<const uint8*>( Instances );
		Constants[NumConstants].Size = static_cast<uint32>( sizeof( FForwardMeshInstance ) ) * ( 1u << InstanceTier );
		++NumConstants;
	}
	if ( Draw.bTransient )
	{
		FGraphicsPipelineTransientDraw Transient; // 借用値は既存のフレーム転送領域へコピーされる。
		Transient.Pipeline = Pipeline;
		Transient.SceneLinearPipeline = ScenePipeline;
		Transient.Vertices = Draw.Vertices;
		Transient.VertexCount = Draw.NumVertices;
		Transient.VertexStride = static_cast<uint32>( sizeof( FDrawVertex3D ) );
		Transient.Indices = Draw.Indices ? Draw.Indices + Draw.FirstIndex : nullptr;
		Transient.IndexCount = Draw.Indices ? Draw.IndexCount : 0;
		Transient.Constants = TArrayView<const FGraphicsConstantBytes>( Constants, NumConstants );
		Transient.Textures = TArrayView<const FTextureResourceHandle>( SlotTextures, NumSlotTextures );
		return Geometry.QueueGraphicsPipelineTransient( Transient );
	}
	FGraphicsPipelineDraw Command;
	Command.Pipeline = Pipeline;
	Command.SceneLinearPipeline = ScenePipeline;
	Command.VertexBuffer = Mesh->Vertices;
	Command.VertexOffset = 0;
	Command.VertexCount = static_cast<uint32>( Mesh->NumVertices );
	Command.IndexBuffer = Mesh->Indices;
	Command.IndexOffset = static_cast<uint64>( Draw.FirstIndex ) * sizeof( uint32 );
	Command.IndexCount = static_cast<uint32>( Draw.IndexCount );
	Command.IndexFormat = EGeometryIndexFormat::UInt32;
	Command.InstanceCount = static_cast<uint32>( NumInstances );
	Command.Constants = TArrayView<const FGraphicsConstantBytes>( Constants, NumConstants );
	const FBufferResourceHandle SkinBuffers[1] = { Mesh->Skin }; // 構造化バッファ（t2）。GPU スキニングだけ。
	Command.Buffers = TArrayView<const FBufferResourceHandle>( SkinBuffers, bSkinnedDraw ? 1 : 0 );
	Command.Textures = TArrayView<const FTextureResourceHandle>( SlotTextures, NumSlotTextures );
	Command.PinnedBytes = Mesh->Bytes; // 結果を待たずに積むときの、保持量の見積もり。
	if ( InstanceTier == 0 && !bSkinnedDraw && !bDepth && !Draw.Meshlets.IsEmpty() )
	{
		Command.Meshlets = Draw.Meshlets;
		Command.MeshletClipMatrix = Draw.bCullMeshlets ? Draw.ClipMatrix : nullptr;
		Command.bCullMeshletNormalCones = Draw.bCullMeshlets && Draw.bCullMeshletNormalCones;
		Command.bCullMeshletsWithDepth = Draw.bCullMeshlets && Draw.bCullMeshletsWithDepth;
	}
	if ( InstanceTier > 0 )
	{
		return Geometry.DrawGraphicsPipeline( Command ); // 実行の成功を待つ。失敗時は個体ごとの描画へ戻せる。
	}
	const bool bDrawn = Geometry.QueueGraphicsPipeline( Command );
	if ( !bDrawn )
	{
		// 描画のたびにログを出すと、拒否が続くとき（転送領域の予算の超過など）に、1 フレームに数千行になり、それ自体が負荷になる。1 度だけ知らせる。
		NBackendSupport::ReportUnsupported( "DX12", "A draw rejected by the GPU forward path", "the draws are drawn by the slower CPU path; this is reported once (possible causes: the per-frame upload budget is used up, for example by very many skinned draws, or the GPU refused the draw)" );
	}
	return bDrawn;
}
