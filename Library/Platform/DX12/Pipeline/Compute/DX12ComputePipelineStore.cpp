// SPDX-License-Identifier: MIT
#include "DX12ComputePipelineStore.h"
#include "Library/Core/Memory/Memory.h"
#include "Library/Core/Render/RenderResourceSerial.h"
#include "Library/Platform/DX12/Resource/Texture/DX12TextureFormat.h"
#include <d3dcompiler.h>
#include <d3d12shader.h>
#include <dxcapi.h>

#pragma comment( lib, "d3dcompiler.lib" )

namespace
{
	// バイト列から値を読む。呼び出し側が読み取り範囲を先に確認する。
	uint32 ReadUInt32( const uint8 *Bytes )
	{
		uint32 Value = 0; // バイナリのリトルエンディアンの値。
		FMemory::Memcpy( &Value, Bytes, sizeof( Value ) );
		return Value;
	}

	// DXBC という共通ヘッダーの内側を調べ、DXIL 部品の有無を判定する。範囲外の表や部品は失敗。
	bool InspectContainer( TArrayView<const uint8> Bytecode, bool &bOutDxil )
	{
		constexpr uint32 HeaderSize = 32; // サイズと部品数の後ろに、32 ビットの位置一覧が続く。
		constexpr uint32 OffsetSize = sizeof( uint32 ); // 位置一覧の1項目の大きさ。
		constexpr uint32 PartHeaderSize = 8; // 部品名の4文字と、後続データの大きさ。
		const uint8 *Bytes = Bytecode.GetData(); // Build が先に検査した読み取り範囲。
		const uint32 Size = static_cast<uint32>( Bytecode.Num() ); // 呼び出し側が渡した全体の大きさ。
		const uint32 PartCount = ReadUInt32( Bytes + 28 ); // ヘッダーが宣言する部品数。
		if ( ReadUInt32( Bytes + 24 ) != Size || PartCount == 0 || PartCount > ( Size - HeaderSize ) / OffsetSize )
		{
			return false;
		}
		const uint32 TableEnd = HeaderSize + PartCount * OffsetSize; // 部品が置ける最初の位置。
		bOutDxil = false;
		for ( uint32 Index = 0; Index < PartCount; ++Index )
		{
			const uint32 Offset = ReadUInt32( Bytes + HeaderSize + Index * OffsetSize ); // 部品ヘッダーの位置。
			if ( Offset < TableEnd || Offset > Size - PartHeaderSize || ReadUInt32( Bytes + Offset + 4 ) > Size - Offset - PartHeaderSize )
			{
				return false;
			}
			bOutDxil |= FMemory::Memcmp( Bytes + Offset, "DXIL", 4 ) == 0;
		}
		return true;
	}
}

CDX12ComputePipelineStore::~CDX12ComputePipelineStore()
{
	ResetAfterGPUIdle();
}

bool CDX12ComputePipelineStore::Initialize( ID3D12Device *InDevice )
{
	if ( Device || !InDevice )
	{
		return false;
	}
	Device = InDevice;
	return true;
}

void CDX12ComputePipelineStore::CollectAfterGPUIdle()
{
	Retired.Reset();
}

void CDX12ComputePipelineStore::ResetAfterGPUIdle()
{
	Retired.Reset();
	Pipelines.Reset();
	Device.Reset();
	if ( DxCompiler )
	{
		FreeLibrary( DxCompiler );
		DxCompiler = nullptr;
	}
}

bool CDX12ComputePipelineStore::ReflectShader( TArrayView<const uint8> Bytecode, bool bDxil, Microsoft::WRL::ComPtr<ID3D12ShaderReflection> &Out )
{
	if ( !bDxil )
	{
		return SUCCEEDED( D3DReflect( Bytecode.GetData(), static_cast<SIZE_T>( Bytecode.Num() ), IID_PPV_ARGS( &Out ) ) );
	}
	if ( !DxCompiler )
	{
		// 実行ファイルの隣とシステムの置き場だけを探す。作業フォルダーや PATH は参照しない。
		DxCompiler = LoadLibraryExW( L"dxcompiler.dll", nullptr, LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32 );
	}
	if ( !DxCompiler )
	{
		return false;
	}
	const auto Create = reinterpret_cast<DxcCreateInstanceProc>( GetProcAddress( DxCompiler, "DxcCreateInstance" ) ); // DXC が公開する COM オブジェクトの生成入口。
	Microsoft::WRL::ComPtr<IDxcUtils> Utils; // コンテナの反射を作る間だけ保持する。
	if ( !Create || FAILED( Create( CLSID_DxcUtils, IID_PPV_ARGS( &Utils ) ) ) )
	{
		return false;
	}
	const DxcBuffer Source = { Bytecode.GetData(), static_cast<SIZE_T>( Bytecode.Num() ), 0 }; // コンパイル済みのコンテナ全体。
	return SUCCEEDED( Utils->CreateReflection( &Source, IID_PPV_ARGS( &Out ) ) );
}

bool CDX12ComputePipelineStore::Build( TArrayView<const uint8> Bytecode, TArrayView<const FComputeBufferSlot> Slots, TArrayView<const FComputeTextureSlot> TextureSlots, TArrayView<const FComputeSamplerSlot> SamplerSlots, FDX12ComputePipelineBinding &Out )
{
	if ( !Device || !Bytecode.GetData() || Bytecode.Num() < 32 || Bytecode.Num() > MaxBytecodeBytes || FMemory::Memcmp( Bytecode.GetData(), "DXBC", 4 ) != 0 || Slots.Num() < 0 || TextureSlots.Num() < 0 || Slots.Num() > MaxSlots || TextureSlots.Num() > MaxSlots || Slots.Num() + TextureSlots.Num() <= 0 || Slots.Num() + TextureSlots.Num() > MaxSlots || ( Slots.Num() != 0 && !Slots.GetData() ) || ( TextureSlots.Num() != 0 && !TextureSlots.GetData() ) )
	{
		return false;
	}
	if ( SamplerSlots.Num() < 0 || SamplerSlots.Num() > MaxSamplers || ( SamplerSlots.Num() != 0 && !SamplerSlots.GetData() ) )
	{
		return false;
	}
	bool bDxil = false; // 共通コンテナ内のシェーダー形式。
	if ( !InspectContainer( Bytecode, bDxil ) )
	{
		return false;
	}
	for ( int32 Index = 0; Index < Slots.Num(); ++Index )
	{
		const FComputeBufferSlot &Slot = Slots[Index]; // 明示した配置と、その場所を検査する。
		const bool bConstant = Slot.Layout == EComputeBufferLayout::Constant; // 定数は独立したbの名前空間を使う。
		const uint32 Limit = bConstant ? 14u : Slot.Access == ERenderBufferShaderAccess::Read ? 128u
																							  : 64u; // 初期DX12の場所の上限。
		if ( Slot.Layout > EComputeBufferLayout::Constant || ( Slot.Access != ERenderBufferShaderAccess::Read && Slot.Access != ERenderBufferShaderAccess::ReadWrite ) || Slot.Binding >= Limit || ( bConstant && Slot.Access != ERenderBufferShaderAccess::Read ) || ( Slot.Layout == EComputeBufferLayout::Structured ? Slot.ElementStride < 4 || Slot.ElementStride > 2048 || Slot.ElementStride % 4 != 0 : Slot.ElementStride != 0 ) )
		{
			return false;
		}
		for ( int32 Earlier = 0; Earlier < Index; ++Earlier )
		{
			const FComputeBufferSlot &Previous = Slots[Earlier]; // RAWと構造体配列は同じt／uの場所を占める。
			if ( Previous.Access == Slot.Access && ( Previous.Layout == EComputeBufferLayout::Constant ) == bConstant && Previous.Binding == Slot.Binding )
			{
				return false;
			}
		}
	}
	FComputeTextureCapabilities Capabilities; // 画像を使うプログラムだけ、実行先の対応能力を確認する。
	if ( TextureSlots.Num() != 0 && !NDX12TextureFormat::GetComputeCapabilities( Device.Get(), Capabilities ) )
	{
		return false;
	}
	for ( int32 Index = 0; Index < TextureSlots.Num(); ++Index )
	{
		const FComputeTextureSlot &Slot = TextureSlots[Index]; // バッファと共有するt／uの場所。
		const bool bReadAccess = Slot.Access == EComputeTextureAccess::Read; // 書き込み用には読み書き両方の能力が要る。
		bool bFormatSupported = false; // 形式または用途をデバイスが提供しなければ登録しない。
		switch ( Slot.Format )
		{
		case EComputeTextureFormat::RGBA8: bFormatSupported = bReadAccess ? Capabilities.bRGBA8Read : Capabilities.bRGBA8ReadWrite; break;
		case EComputeTextureFormat::RGBA16F: bFormatSupported = bReadAccess ? Capabilities.bRGBA16FRead : Capabilities.bRGBA16FReadWrite; break;
		case EComputeTextureFormat::R32Float: bFormatSupported = bReadAccess && Capabilities.bR32FloatRead; break;
		case EComputeTextureFormat::R32UInt: bFormatSupported = bReadAccess ? Capabilities.bR32UIntRead : Capabilities.bR32UIntReadWrite; break;
			case EComputeTextureFormat::R16UInt: bFormatSupported = bReadAccess && Capabilities.bR16UIntRead3D; break;
			case EComputeTextureFormat::R8UNorm: bFormatSupported = bReadAccess ? Capabilities.bR8UNormRead : Capabilities.bR8UNormReadWrite; break;
		default: break;
		}
		const uint32 SlotLimit = Slot.Access == EComputeTextureAccess::Read ? 128u : 64u; // 場所の上限。配列は末尾の要素まで収める。
		if ( ( Slot.Access != EComputeTextureAccess::Read && Slot.Access != EComputeTextureAccess::ReadWrite ) || Slot.Binding >= SlotLimit || !bFormatSupported )
		{
			return false;
		}
		if ( Slot.ArrayCount == 0 || Slot.ArrayCount > MaxTextureArray || ( Slot.ArrayCount > 1 && bReadAccess ) || Slot.ArrayCount > SlotLimit - Slot.Binding || Slot.Dimension > EComputeTextureDimension::Texture3D || ( Slot.Dimension == EComputeTextureDimension::Texture3D ) != ( Slot.Format == EComputeTextureFormat::R16UInt ) || ( Slot.Dimension == EComputeTextureDimension::Texture3D && !bReadAccess ) )
		{
			return false;
		}
		for ( int32 Earlier = 0; Earlier < Index; ++Earlier )
		{
			const FComputeTextureSlot &Previous = TextureSlots[Earlier]; // 配列が占める連続した場所も重ねない。
			if ( Previous.Access == Slot.Access && Previous.Binding < Slot.Binding + Slot.ArrayCount && Slot.Binding < Previous.Binding + Previous.ArrayCount )
			{
				return false;
			}
		}
		for ( const FComputeBufferSlot &Buffer : Slots )
		{
			const bool bRead = Buffer.Access == ERenderBufferShaderAccess::Read; // 定数のbは画像と競合しない。
			if ( Buffer.Layout != EComputeBufferLayout::Constant && bRead == ( Slot.Access == EComputeTextureAccess::Read ) && Buffer.Binding >= Slot.Binding && Buffer.Binding < Slot.Binding + Slot.ArrayCount )
			{
				return false;
			}
		}
	}
	for ( int32 Index = 0; Index < SamplerSlots.Num(); ++Index )
	{
		const FComputeSamplerSlot &Sampler = SamplerSlots[Index]; // プログラムに固定する補間と範囲外の扱い。
		if ( Sampler.Binding >= MaxSamplerBinding || Sampler.Filter > EComputeSamplerFilter::Linear || Sampler.Address > EComputeSamplerAddress::ZeroBorder )
		{
			return false;
		}
		for ( int32 Earlier = 0; Earlier < Index; ++Earlier )
		{
			if ( SamplerSlots[Earlier].Binding == Sampler.Binding )
			{
				return false;
			}
		}
	}
	if ( SamplerSlots.Num() != 0 && !Capabilities.bIntegerSampling )
	{
		for ( const FComputeTextureSlot &Slot : TextureSlots )
		{
			if ( Slot.Format == EComputeTextureFormat::R32UInt || Slot.Format == EComputeTextureFormat::R16UInt )
			{
				return false; // 整数画像をsamplerで読むには、拡張画像操作が要る。
			}
		}
	}
	Microsoft::WRL::ComPtr<ID3D12ShaderReflection> Reflection; // バイナリに残っている段と使用資源の情報。
	D3D12_SHADER_DESC Shader = {}; // バイナリが要求するcomputeの段と資源数。
	if ( !ReflectShader( Bytecode, bDxil, Reflection ) || FAILED( Reflection->GetDesc( &Shader ) ) || D3D12_SHVER_GET_TYPE( Shader.Version ) != D3D12_SHVER_COMPUTE_SHADER || Shader.BoundResources != static_cast<UINT>( Slots.Num() + TextureSlots.Num() + SamplerSlots.Num() ) )
	{
		return false;
	}
	const UINT Major = D3D12_SHVER_GET_MAJOR( Shader.Version ); // バイナリが使用したシェーダーモデル。
	const UINT Minor = D3D12_SHVER_GET_MINOR( Shader.Version ); // シェーダーモデルの小版。
	if ( bDxil )
	{
		D3D12_FEATURE_DATA_SHADER_MODEL Model = { static_cast<D3D_SHADER_MODEL>( ( Major << 4 ) | Minor ) }; // 実際にバイナリが要求する版を照会する。
		const D3D_SHADER_MODEL Requested = Model.HighestShaderModel; // 照会による書き替え前の要求値。
		if ( Major != 6 || FAILED( Device->CheckFeatureSupport( D3D12_FEATURE_SHADER_MODEL, &Model, sizeof( Model ) ) ) || Model.HighestShaderModel < Requested )
		{
			return false;
		}
	}
	else if ( Major != 5 || Minor > 1 )
	{
		return false;
	}
	UINT ThreadsX = 0, ThreadsY = 0, ThreadsZ = 0; // 一グループが使うスレッド数。
	const UINT Threads = Reflection->GetThreadGroupSize( &ThreadsX, &ThreadsY, &ThreadsZ ); // GPUへ渡す前に上限も照合する。
	if ( Threads == 0 || Threads > 1024 || ThreadsX == 0 || ThreadsX > 1024 || ThreadsY == 0 || ThreadsY > 1024 || ThreadsZ == 0 || ThreadsZ > 64 )
	{
		return false;
	}
	TArray<uint32> MinimumBytes; // 定数の最小範囲を、slotの並びへ対応させる。
	MinimumBytes.SetNum( Slots.Num() );
	for ( UINT Index = 0; Index < Shader.BoundResources; ++Index )
	{
		D3D12_SHADER_INPUT_BIND_DESC Binding = {}; // バイナリが実際に使う種類と場所。
		// DXC は資源情報を削ったバイト列でも型や場所を返す。名前が欠けると定数の宣言を正しく特定できない。
		if ( FAILED( Reflection->GetResourceBindingDesc( Index, &Binding ) ) || Binding.Space != 0 || Binding.BindCount == 0 || ( bDxil && ( !Binding.Name || Binding.Name[0] == '\0' ) ) )
		{
			return false;
		}
		if ( Binding.Type == D3D_SIT_SAMPLER )
		{
			bool bSamplerMatched = false; // 宣言した場所と、一つだけのsamplerの一致。
			for ( const FComputeSamplerSlot &Sampler : SamplerSlots )
			{
				bSamplerMatched |= Sampler.Binding == Binding.BindPoint && Binding.BindCount == 1;
			}
			if ( !bSamplerMatched )
			{
				return false;
			}
			continue;
		}
		const bool bTextureRead = Binding.Type == D3D_SIT_TEXTURE; // Load・標本化で読むTexture2D／Texture3D。
		const bool bTextureWrite = Binding.Type == D3D_SIT_UAV_RWTYPED; // 形式付き画像の読み書き。
		if ( bTextureRead || bTextureWrite )
		{
			const UINT Components = Binding.uFlags & D3D_SIF_TEXTURE_COMPONENTS; // 0なら1成分(float)、D3D_SIF_TEXTURE_COMPONENTSなら4成分(float4)。
			const bool bFourComponents = Components == D3D_SIF_TEXTURE_COMPONENTS; // RGBA8に対応する4成分。
			const bool bThreeComponents = Components == D3D_SIF_TEXTURE_COMPONENT_1; // 法線のように3成分で読む宣言。読み取りだけ、4成分の画像から読む。
			const bool bOneComponent = Components == 0; // 1画素に1つの値を持つ。
			const bool bScalarUInt = bOneComponent && Binding.ReturnType == D3D_RETURN_TYPE_UINT; // R32UIntの読み取り・読み書き。
			const bool bScalarFloat = bOneComponent && ( Binding.ReturnType == D3D_RETURN_TYPE_FLOAT || Binding.ReturnType == D3D_RETURN_TYPE_UNORM ); // R32Floatの読み取り、R8UNormの読み書き。
			const bool bColor = ( bFourComponents || ( bThreeComponents && !bTextureWrite ) ) && ( Binding.ReturnType == D3D_RETURN_TYPE_FLOAT || Binding.ReturnType == D3D_RETURN_TYPE_UNORM ); // 色画像の読み取り・読み書き。
			const bool bVolume = Binding.Dimension == D3D_SRV_DIMENSION_TEXTURE3D; // 三次元は読み取りの整数画像だけ。
			if ( ( Binding.Dimension != D3D_SRV_DIMENSION_TEXTURE2D && !( bVolume && bScalarUInt && bTextureRead ) ) || ( !bScalarUInt && !bScalarFloat && !bColor ) )
			{
				return false;
			}
			const EComputeTextureAccess Access = bTextureWrite ? EComputeTextureAccess::ReadWrite : EComputeTextureAccess::Read; // 画像の用途を宣言と照合する。
			bool bMatched = false; // 列挙順でなく、種類と場所・成分数適合で照合する。
			for ( const FComputeTextureSlot &Slot : TextureSlots )
			{
				const bool bFormatMatches = ( bScalarUInt && Slot.Format == ( bVolume ? EComputeTextureFormat::R16UInt : EComputeTextureFormat::R32UInt ) ) || ( bScalarFloat && ( ( Slot.Format == EComputeTextureFormat::R32Float && !bTextureWrite ) || Slot.Format == EComputeTextureFormat::R8UNorm ) ) || ( bColor && ( Slot.Format == EComputeTextureFormat::RGBA8 || Slot.Format == EComputeTextureFormat::RGBA16F ) ); // 宣言した画像とシェーダーの画素型の一致。
				bMatched |= Slot.Access == Access && bFormatMatches && ( Slot.Dimension == EComputeTextureDimension::Texture3D ) == bVolume && Slot.Binding == Binding.BindPoint && Slot.ArrayCount == Binding.BindCount; // 配列は要素数まで一致させる。
			}
			if ( !bMatched )
			{
				return false;
			}
			continue;
		}
		if ( Binding.BindCount != 1 )
		{
			return false; // 配列はまだ画像だけ。
		}
		const bool bConstant = Binding.Type == D3D_SIT_CBUFFER; // counter付きの配列は今回の契約に含めない。
		const bool bStructured = Binding.Type == D3D_SIT_STRUCTURED || Binding.Type == D3D_SIT_UAV_RWSTRUCTURED; // 型付き配列とは区別する。
		const bool bRaw = Binding.Type == D3D_SIT_BYTEADDRESS || Binding.Type == D3D_SIT_UAV_RWBYTEADDRESS; // 従来のバイト列。
		if ( ( !bConstant && !bStructured && !bRaw ) || ( !bConstant && Binding.Dimension != D3D_SRV_DIMENSION_BUFFER ) )
		{
			return false;
		}
		const EComputeBufferLayout Layout = bConstant ? EComputeBufferLayout::Constant : bStructured ? EComputeBufferLayout::Structured
																									 : EComputeBufferLayout::Raw; // API共通の配置へ照合する。
		const ERenderBufferShaderAccess Access = Binding.Type == D3D_SIT_UAV_RWSTRUCTURED || Binding.Type == D3D_SIT_UAV_RWBYTEADDRESS ? ERenderBufferShaderAccess::ReadWrite : ERenderBufferShaderAccess::Read; // 実際の書き込みの有無。
		bool bMatched = false; // バイナリの列挙順に依存させない。
		for ( int32 SlotIndex = 0; SlotIndex < Slots.Num(); ++SlotIndex )
		{
			const FComputeBufferSlot &Slot = Slots[SlotIndex]; // dispatchで渡す順番の宣言。
			if ( Slot.Binding != Binding.BindPoint || Slot.Access != Access || Slot.Layout != Layout )
			{
				continue;
			}
			if ( bStructured && Slot.ElementStride != Binding.NumSamples )
			{
				return false;
			}
			if ( bConstant )
			{
				D3D12_SHADER_BUFFER_DESC Buffer = {}; // コンパイラーが宣言した定数の必要範囲。
				ID3D12ShaderReflectionConstantBuffer *Constants = Reflection->GetConstantBufferByName( Binding.Name ); // Reflectionが所有する借用先。
				if ( !Constants || FAILED( Constants->GetDesc( &Buffer ) ) || Buffer.Type != D3D_CT_CBUFFER || Buffer.Size == 0 || Buffer.Size > 65536 )
				{
					return false;
				}
				MinimumBytes[SlotIndex] = Buffer.Size;
			}
			bMatched = true;
		}
		if ( !bMatched )
		{
			return false;
		}
	}
	TArray<D3D12_DESCRIPTOR_RANGE> Ranges; // 各slotを一つのサイズ付きCBV／SRV／UAVへ対応させる。
	TArray<D3D12_ROOT_PARAMETER> Parameters; // 配列の順をdispatchのバッファ列へ対応させる。
	Ranges.SetNum( Slots.Num() + TextureSlots.Num() );
	Parameters.SetNum( Ranges.Num() );
	for ( int32 Index = 0; Index < Ranges.Num(); ++Index )
	{
		if ( Index < Slots.Num() )
		{
			Ranges[Index].RangeType = Slots[Index].Layout == EComputeBufferLayout::Constant ? D3D12_DESCRIPTOR_RANGE_TYPE_CBV : Slots[Index].Access == ERenderBufferShaderAccess::Read ? D3D12_DESCRIPTOR_RANGE_TYPE_SRV
																																													   : D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
			Ranges[Index].BaseShaderRegister = Slots[Index].Binding;
		}
		else
		{
			const FComputeTextureSlot &Slot = TextureSlots[Index - Slots.Num()]; // バッファの後ろに画像を配置する。
			Ranges[Index].RangeType = Slot.Access == EComputeTextureAccess::Read ? D3D12_DESCRIPTOR_RANGE_TYPE_SRV : D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
			Ranges[Index].BaseShaderRegister = Slot.Binding;
		}
		Ranges[Index].NumDescriptors = Index < Slots.Num() ? 1u : TextureSlots[Index - Slots.Num()].ArrayCount; // 配列は一つの表に要素の数だけ並べる。
		Parameters[Index].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		Parameters[Index].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		Parameters[Index].DescriptorTable.NumDescriptorRanges = 1;
		Parameters[Index].DescriptorTable.pDescriptorRanges = &Ranges[Index];
	}
	TArray<D3D12_STATIC_SAMPLER_DESC> StaticSamplers; // 宣言したsamplerを、ルートシグネチャへ固定する。
	for ( const FComputeSamplerSlot &Sampler : SamplerSlots )
	{
		D3D12_TEXTURE_ADDRESS_MODE Address = D3D12_TEXTURE_ADDRESS_MODE_BORDER; // 範囲外の座標の扱い。
		if ( Sampler.Address == EComputeSamplerAddress::Clamp )
		{
			Address = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		}
		else if ( Sampler.Address == EComputeSamplerAddress::Wrap )
		{
			Address = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		}
		D3D12_STATIC_SAMPLER_DESC Desc = {}; // 三軸に同じ扱いを与える。
		Desc.Filter = Sampler.Filter == EComputeSamplerFilter::Point ? D3D12_FILTER_MIN_MAG_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		Desc.AddressU = Address;
		Desc.AddressV = Address;
		Desc.AddressW = Address;
		Desc.MaxAnisotropy = 1;
		Desc.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
		Desc.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
		Desc.MinLOD = 0.0f;
		Desc.MaxLOD = D3D12_FLOAT32_MAX;
		Desc.ShaderRegister = Sampler.Binding;
		Desc.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		StaticSamplers.Add( Desc );
	}
	D3D12_ROOT_SIGNATURE_DESC Root = {}; // プログラム専用の配置。UIの配置を使い回さない。
	Root.NumStaticSamplers = static_cast<UINT>( StaticSamplers.Num() );
	Root.pStaticSamplers = StaticSamplers.GetData();
	Root.NumParameters = static_cast<UINT>( Parameters.Num() );
	Root.pParameters = Parameters.GetData();
	Microsoft::WRL::ComPtr<ID3DBlob> Serialized; // 作成中だけ保持する配置のバイナリ。
	FDX12ComputePipelineBinding Created; // 完成前に登録表へ公開しない実体。
	if ( FAILED( D3D12SerializeRootSignature( &Root, D3D_ROOT_SIGNATURE_VERSION_1, &Serialized, nullptr ) ) || FAILED( Device->CreateRootSignature( 0, Serialized->GetBufferPointer(), Serialized->GetBufferSize(), IID_PPV_ARGS( &Created.Root ) ) ) )
	{
		return false;
	}
	D3D12_COMPUTE_PIPELINE_STATE_DESC Desc = {}; // 検査を終えたバイナリと配置。
	Desc.pRootSignature = Created.Root.Get();
	Desc.CS = { Bytecode.GetData(), static_cast<SIZE_T>( Bytecode.Num() ) };
	if ( FAILED( Device->CreateComputePipelineState( &Desc, IID_PPV_ARGS( &Created.Pipeline ) ) ) )
	{
		return false;
	}
	Created.Slots = Slots.ToArray();
	Created.TextureSlots = TextureSlots.ToArray();
	Created.MinimumBytes = MoveTemp( MinimumBytes );
	Out = MoveTemp( Created );
	return true;
}

FComputePipelineHandle CDX12ComputePipelineStore::CreateComputePipeline( TArrayView<const uint8> Bytecode, TArrayView<const FComputeBufferSlot> Slots )
{
	return CreateComputePipelineWithTextures( Bytecode, Slots, {} );
}

FComputePipelineHandle CDX12ComputePipelineStore::CreateComputePipelineWithTextures( TArrayView<const uint8> Bytecode, TArrayView<const FComputeBufferSlot> Slots, TArrayView<const FComputeTextureSlot> TextureSlots )
{
	return CreateComputePipelineWithSamplers( Bytecode, Slots, TextureSlots, {} );
}

FComputePipelineHandle CDX12ComputePipelineStore::CreateComputePipelineWithSamplers( TArrayView<const uint8> Bytecode, TArrayView<const FComputeBufferSlot> Slots, TArrayView<const FComputeTextureSlot> TextureSlots, TArrayView<const FComputeSamplerSlot> SamplerSlots )
{
	if ( Pipelines.Num() + Retired.Num() >= MaxPipelines )
	{
		return FComputePipelineHandle();
	}
	FDX12ComputePipelineBinding Created; // バイナリの検査後に完成した実体。
	if ( !Build( Bytecode, Slots, TextureSlots, SamplerSlots, Created ) )
	{
		return FComputePipelineHandle();
	}
	const FComputePipelineHandle Handle( NRenderResourceSerial::Allocate() ); // 再初期化や別の所有先と重ならない番号。
	if ( !Handle.IsValid() )
	{
		return FComputePipelineHandle();
	}
	Pipelines.Add( Handle.Value, MoveTemp( Created ) );
	return Handle;
}

void CDX12ComputePipelineStore::ReleaseComputePipeline( FComputePipelineHandle Pipeline )
{
	if ( FDX12ComputePipelineBinding *Found = Pipelines.Find( Pipeline.Value ) )
	{
		Retired.Add( MoveTemp( *Found ) );
		Pipelines.Remove( Pipeline.Value );
	}
}

bool CDX12ComputePipelineStore::UsesDevice( ID3D12Device *InDevice ) const
{
	return Device && Device.Get() == InDevice;
}

bool CDX12ComputePipelineStore::AcquirePipeline( FComputePipelineHandle Pipeline, FDX12ComputePipelineBinding &Out ) const
{
	const FDX12ComputePipelineBinding *Found = Pipelines.Find( Pipeline.Value ); // 現在も登録されているプログラム。
	if ( !Found )
	{
		return false;
	}
	Out = *Found;
	return true;
}
