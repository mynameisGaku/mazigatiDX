#include "AmbientOcclusion.h"

#include "Library/Core/File/File.h"
#include "Library/Core/Interfaces/Render/IComputePipelineResources.h"
#include "Library/Core/Interfaces/Render/IComputeShaderAssets.h"
#include "Library/Core/Interfaces/Render/IRenderBufferResources.h"
#include "Library/Core/Interfaces/Render/IRenderTextureResources.h"
#include "Library/Core/Interfaces/Render/ITextureDrawSource.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Memory/Memory.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/AmbientOcclusion/AmbientOcclusionShaders.h"
#include "Library/Framework/Render/Deferred/DeferredShaders.h"
#include "Library/Framework/Render/Draw/DrawContext.h"

DEFINE_LOG_CATEGORY_STATIC( LogAmbientOcclusion, Log )

namespace
{
	// 計算シェーダーと表の置き場（実行時に読む）
	constexpr const char* ContentFolder = "Engine:/AmbientOcclusion/";

	// 遮蔽の表（24 x 24 x 16、16 ビット整数）の寸法
	constexpr int32 TableWidth = 24;
	constexpr int32 TableHeight = 24;
	constexpr int32 TableDepth = 16;

	// 手放した定数バッファを、解放するまでに待つ記録の回数（記録した命令が、スレッドを越えて、少し遅れて実行されても、番号が生きているように）
	constexpr int32 RetireFrames = 4;

	// 8 x 8 のスレッドの群れで、1 辺 Size 画素を覆うのに要る群れの数
	uint32 GetGroups( int32 Size, int32 GroupSize )
	{
		return static_cast<uint32>( ( Size + GroupSize - 1 ) / GroupSize );
	}

	// 定数を、256 バイトの倍数の定数バッファに置く
	FBufferResourceHandle MakeConstantBuffer( IRenderBufferResources& Buffers, const void* Data, int32 Size )
	{
		TArray<uint8> Bytes;
		Bytes.SetNum( 256 );
		FMemory::Memset( Bytes.GetData(), 0, 256 );
		FMemory::Memcpy( Bytes.GetData(), Data, Size );
		return Buffers.CreateBuffer( TArrayView<const uint8>( Bytes.GetData(), Bytes.Num() ), ERenderBufferShaderAccess::Read );
	}

	// 実行先が選んだシェーダーか、共通の遮蔽表を読む。未対応と空のファイルは拒否する。
	bool ReadContent( CAssetSubsystem& Assets, const FString& VirtualPath, TArray<uint8>& OutBytes )
	{
		if ( VirtualPath.IsEmpty() )
		{
			return false;
		}
		const TOptional<FString> Path = Assets.ResolvePath( VirtualPath ); // 仮想パスを配布先の実ファイルに変換する。
		if ( !Path.IsSet() || !NFile::ReadAllBytes( Path.GetValue(), OutBytes ) || OutBytes.IsEmpty() )
		{
			LOG( LogAmbientOcclusion, Warning, "Cannot read %s", VirtualPath.GetData() );
			return false;
		}
		return true;
	}

	// 入力の変換のシェーダー 1 つ（OCCLUSION_OUTPUT_DEPTH で出力を切り替える）
	TSharedPtr<CShader> CompileInputs( bool bDepth )
	{
		const FString Source = FString( NDeferredShaders::GetGBufferReadSource() ) + ( bDepth ? "#define OCCLUSION_OUTPUT_DEPTH 1\n" : "#define OCCLUSION_OUTPUT_DEPTH 0\n" ) + NAmbientOcclusionShaders::GetInputsSource();
		FString Message;
		TSharedPtr<CShader> Compiled = CShader::Compile( EShaderStage::Pixel, Source, "main", &Message );
		if ( !Compiled.IsValid() )
		{
			LOG( LogAmbientOcclusion, Warning, "Cannot compile the occlusion inputs shader: %s", Message.GetData() );
		}
		return Compiled;
	}

	// 入力の変換の定数（b4）。世界の法線を視点空間へ回す 3 つの軸と、奥行きの範囲
	struct FOcclusionInputsConstants
	{
		FVector4 Right;
		FVector4 Up;
		FVector4 Forward;
		FVector4 Range; // x: Near、y: Far
	};
}

CAmbientOcclusion::~CAmbientOcclusion()
{
	Release();
}

bool CAmbientOcclusion::Fail( const char* Reason )
{
	LOG( LogAmbientOcclusion, Warning, "Ambient occlusion is not available: %s", Reason );
	Release();
	return false;
}

void CAmbientOcclusion::ReleaseBuffers( const FConstantBuffers& Buffers ) const
{
	IRenderBufferResources* BufferResources = GetAppSubsystem<IRenderBufferResources>();
	if ( BufferResources == nullptr )
	{
		return;
	}
	for ( const FBufferResourceHandle Handle : { Buffers.Prepass, Buffers.Main, Buffers.Filter } )
	{
		if ( Handle.IsValid() )
		{
			BufferResources->ReleaseBuffer( Handle );
		}
	}
}

void CAmbientOcclusion::Release()
{
	// 実行時の窓口が、もう無いとき（エンジンの終了のあと）は、資源は窓口と一緒に消えている
	IRenderBufferResources* BufferResources = GetAppSubsystem<IRenderBufferResources>();
	IRenderTextureResources* TextureResources = GetAppSubsystem<IRenderTextureResources>();
	IComputePipelineResources* Programs = GetAppSubsystem<IComputePipelineResources>();
	if ( Programs != nullptr )
	{
		for ( const FComputePipelineHandle Program : { PrepassProgram, MainProgram, FilterProgram, ExpandProgram } )
		{
			if ( Program.IsValid() )
			{
				Programs->ReleaseComputePipeline( Program );
			}
		}
	}
	if ( TextureResources != nullptr )
	{
		for ( const FTextureResourceHandle Texture : { Packed, Raw, Filtered, Table } )
		{
			if ( Texture.IsValid() )
			{
				TextureResources->ReleaseTexture( Texture );
			}
		}
	}
	ReleaseBuffers( Current );
	for ( const FRetiredBuffers& Old : Retired )
	{
		ReleaseBuffers( Old.Buffers );
	}
	if ( BufferResources != nullptr && ExpandConstants.IsValid() )
	{
		BufferResources->ReleaseBuffer( ExpandConstants );
	}
	PrepassProgram = FComputePipelineHandle();
	MainProgram = FComputePipelineHandle();
	FilterProgram = FComputePipelineHandle();
	ExpandProgram = FComputePipelineHandle();
	Packed = FTextureResourceHandle();
	Raw = FTextureResourceHandle();
	Filtered = FTextureResourceHandle();
	Table = FTextureResourceHandle();
	Current = FConstantBuffers();
	ExpandConstants = FBufferResourceHandle();
	Retired.Reset();
	bHasConstants = false;
	DepthPixel.Reset();
	NormalPixel.Reset();
	DepthTarget.Reset();
	NormalTarget.Reset();
	Output.Reset();
	bValid = false;
	bLoggedRecordFailure = false;
	Width = 0;
	Height = 0;
	MipCount = 0;
}

bool CAmbientOcclusion::Create( CAssetSubsystem& Assets, const FString& Name, int32 InWidth, int32 InHeight )
{
	Release();
	const int32 Mips = NAmbientOcclusion::GetMipCount( InWidth, InHeight );
	if ( Mips < 1 )
	{
		return Fail( "the size is out of range" );
	}
	IRenderTextureResources* Textures = GetAppSubsystem<IRenderTextureResources>();
	IRenderBufferResources* Buffers = GetAppSubsystem<IRenderBufferResources>();
	IComputePipelineResources* Programs = GetAppSubsystem<IComputePipelineResources>();
	const auto* ShaderAssets = GetAppSubsystem<IComputeShaderAssets>(); // この実行先に合う計算プログラムの場所。
	if ( Textures == nullptr || Buffers == nullptr || Programs == nullptr || !ShaderAssets )
	{
		return Fail( "this backend has no compute shaders" );
	}
	FComputeTextureCapabilities Capabilities;
	if ( !Textures->GetComputeTextureCapabilities( Capabilities ) || !Capabilities.bR32FloatRead || !Capabilities.bR32UIntRead || !Capabilities.bR32UIntReadWrite || !Capabilities.bRGBA16FRead ||
		!Capabilities.bR16UIntRead3D || !Capabilities.bR8UNormRead || !Capabilities.bR8UNormReadWrite || !Capabilities.bIntegerSampling )
	{
		return Fail( "the device lacks a compute texture format it needs (Shader Model 6.7 integer sampling)" );
	}

	// 入力の変換のシェーダーと、描画先（奥行き: 32 ビット 1 チャンネル、法線: 16 ビット RGBA）
	DepthPixel = CompileInputs( true );
	NormalPixel = CompileInputs( false );
	if ( !DepthPixel.IsValid() || !NormalPixel.IsValid() )
	{
		return Fail( "the input shaders do not compile" );
	}
	FRenderTargetDesc DepthDesc;
	DepthDesc.Width = InWidth;
	DepthDesc.Height = InHeight;
	DepthDesc.bAlpha = false;
	DepthDesc.bDepth = false;
	DepthDesc.Format = ERenderTargetFormat::Float32;
	DepthDesc.Channels = 1;
	FRenderTargetDesc NormalDesc = DepthDesc;
	NormalDesc.Format = ERenderTargetFormat::Float16;
	NormalDesc.Channels = 4;
	DepthTarget = Assets.CreateRenderTarget( Name + "-depth", DepthDesc );
	NormalTarget = Assets.CreateRenderTarget( Name + "-normal", NormalDesc );
	Output = Assets.CreateComputeTexture( Name + "-visibility", InWidth, InHeight );
	if ( !DepthTarget.IsValid() || !NormalTarget.IsValid() || !Output.IsValid() )
	{
		return Fail( "the images cannot be created" );
	}

	// 計算の内容だけを指定し、ファイル形式は実行先の実装に任せる。
	const auto ReadProgram = [&]( const char* Program, TArray<uint8>& Bytes )
	{
		return ReadContent( Assets, ShaderAssets->GetComputeShaderAssetPath( FString( ContentFolder ) + Program ), Bytes );
	};
	TArray<uint8> PrepassBytes; // 深度と法線の準備。
	TArray<uint8> MainBytes; // 遮蔽の判定。
	TArray<uint8> FilterBytes; // 遮蔽の平滑化。
	TArray<uint8> ExpandBytes; // 表示用の画像への変換。
	TArray<uint8> TableBytes; // 実行先に依存しない遮蔽表。
	if ( !ReadProgram( "OcclusionPrepass", PrepassBytes ) || !ReadProgram( "OcclusionMain", MainBytes ) || !ReadProgram( "OcclusionFilter", FilterBytes ) || !ReadProgram( "OcclusionExpand", ExpandBytes ) || !ReadContent( Assets, FString( ContentFolder ) + "OcclusionTable.bin", TableBytes ) )
	{
		return Fail( "the compute shader files are missing" );
	}
	const FComputeBufferSlot ConstantSlot{ 0, ERenderBufferShaderAccess::Read, EComputeBufferLayout::Constant };
	const FComputeTextureSlot PackedRead{ 0, EComputeTextureAccess::Read, EComputeTextureFormat::R32UInt };
	const FComputeTextureSlot NormalRead{ 1, EComputeTextureAccess::Read, EComputeTextureFormat::RGBA16F };
	const FComputeTextureSlot TableRead{ 2, EComputeTextureAccess::Read, EComputeTextureFormat::R16UInt, 1, EComputeTextureDimension::Texture3D };
	const FComputeTextureSlot VisibilityWrite{ 0, EComputeTextureAccess::ReadWrite, EComputeTextureFormat::R8UNorm };
	const FComputeTextureSlot VisibilityRead{ 1, EComputeTextureAccess::Read, EComputeTextureFormat::R8UNorm };
	const FComputeSamplerSlot BorderSampler{ 0, EComputeSamplerFilter::Point, EComputeSamplerAddress::ZeroBorder };
	const FComputeSamplerSlot ClampSampler{ 1, EComputeSamplerFilter::Point, EComputeSamplerAddress::Clamp };
	const FComputeBufferSlot BufferSlots[] = { ConstantSlot };
	const FComputeTextureSlot PrepassTextures[] = { { 0, EComputeTextureAccess::Read, EComputeTextureFormat::R32Float }, NormalRead, { 0, EComputeTextureAccess::ReadWrite, EComputeTextureFormat::R32UInt, 8 } };
	const FComputeTextureSlot MainTextures[] = { PackedRead, NormalRead, TableRead, VisibilityWrite };
	const FComputeSamplerSlot MainSamplers[] = { BorderSampler, ClampSampler };
	const FComputeTextureSlot FilterTextures[] = { PackedRead, VisibilityRead, VisibilityWrite };
	const FComputeTextureSlot ExpandTextures[] = { { 0, EComputeTextureAccess::Read, EComputeTextureFormat::R8UNorm }, { 0, EComputeTextureAccess::ReadWrite, EComputeTextureFormat::RGBA8 } };
	PrepassProgram = Programs->CreateComputePipelineWithTextures( PrepassBytes, BufferSlots, PrepassTextures );
	MainProgram = Programs->CreateComputePipelineWithSamplers( MainBytes, BufferSlots, MainTextures, MainSamplers );
	FilterProgram = Programs->CreateComputePipelineWithSamplers( FilterBytes, BufferSlots, FilterTextures, TArrayView<const FComputeSamplerSlot>( &BorderSampler, 1 ) );
	ExpandProgram = Programs->CreateComputePipelineWithTextures( ExpandBytes, BufferSlots, ExpandTextures );
	if ( !PrepassProgram.IsValid() || !MainProgram.IsValid() || !FilterProgram.IsValid() || !ExpandProgram.IsValid() )
	{
		return Fail( "the backend rejected the compute programs or their resource bindings" );
	}

	// 計算の画像と、遮蔽の表
	const int32 NumTableValues = TableWidth * TableHeight * TableDepth;
	if ( TableBytes.Num() != NumTableValues * static_cast<int32>( sizeof( uint16 ) ) )
	{
		return Fail( "the occlusion table has an unexpected size" );
	}
	TArray<uint16> TableValues;
	TableValues.SetNum( NumTableValues );
	FMemory::Memcpy( TableValues.GetData(), TableBytes.GetData(), TableBytes.Num() );
	Packed = Textures->CreateComputeTextureR32UInt( InWidth, InHeight, static_cast<uint32>( Mips ) );
	Raw = Textures->CreateComputeTextureR8UNorm( InWidth, InHeight );
	Filtered = Textures->CreateComputeTextureR8UNorm( InWidth, InHeight );
	Table = Textures->CreateComputeTexture3DR16UInt( TableWidth, TableHeight, TableDepth, TArrayView<const uint16>( TableValues.GetData(), TableValues.Num() ) );
	FAmbientOcclusionExpandConstants Expand;
	Expand.Width = static_cast<uint32>( InWidth );
	Expand.Height = static_cast<uint32>( InHeight );
	ExpandConstants = MakeConstantBuffer( *Buffers, &Expand, static_cast<int32>( sizeof( Expand ) ) );
	if ( !Packed.IsValid() || !Raw.IsValid() || !Filtered.IsValid() || !Table.IsValid() || !ExpandConstants.IsValid() )
	{
		return Fail( "the compute images cannot be created" );
	}

	Width = InWidth;
	Height = InHeight;
	MipCount = Mips;
	bValid = true;
	return true;
}

bool CAmbientOcclusion::SetSettings( const FAmbientOcclusionSettings& InSettings )
{
	if ( !InSettings.IsValid() )
	{
		return false;
	}
	Settings = InSettings;
	return true;
}

bool CAmbientOcclusion::UpdateConstants( const FAmbientOcclusionConstants& Wanted )
{
	if ( bHasConstants && NAmbientOcclusion::AreConstantsEqual( Wanted, CurrentConstants ) )
	{
		return true;
	}
	IRenderBufferResources* Buffers = GetAppSubsystem<IRenderBufferResources>();
	if ( Buffers == nullptr )
	{
		return false;
	}
	FConstantBuffers Made;
	Made.Prepass = MakeConstantBuffer( *Buffers, &Wanted.Prepass, static_cast<int32>( sizeof( Wanted.Prepass ) ) );
	Made.Main = MakeConstantBuffer( *Buffers, &Wanted.Main, static_cast<int32>( sizeof( Wanted.Main ) ) );
	Made.Filter = MakeConstantBuffer( *Buffers, &Wanted.Filter, static_cast<int32>( sizeof( Wanted.Filter ) ) );
	if ( !Made.Prepass.IsValid() || !Made.Main.IsValid() || !Made.Filter.IsValid() )
	{
		ReleaseBuffers( Made );
		return false;
	}
	if ( bHasConstants )
	{
		// 前のものは、記録済みの命令が使うかもしれないので、数回あとに解放する
		FRetiredBuffers Old;
		Old.Buffers = Current;
		Retired.Add( Old );
	}
	Current = Made;
	CurrentConstants = Wanted;
	bHasConstants = true;
	return true;
}

bool CAmbientOcclusion::Record( FDrawContext& CommandList, const CGBuffer& GBuffer, const FCamera& Camera )
{
	const FCameraViewport Viewport { Width, Height };
	FAmbientOcclusionConstants Wanted;
	ITextureDrawSource* Source = GetAppSubsystem<ITextureDrawSource>();
	FTextureResourceHandle Depth;
	FTextureResourceHandle Normal;
	FTextureResourceHandle OutputResource;
	const bool bReady = bValid && Source != nullptr && GBuffer.IsValid() && GBuffer.GetWidth() == Width && GBuffer.GetHeight() == Height && NAmbientOcclusion::MakeConstants( Camera, Viewport, Settings, MipCount, Wanted ) &&
		Source->GetTextureResource( DepthTarget->GetHandle(), Depth ) && Source->GetTextureResource( NormalTarget->GetHandle(), Normal ) && Output->GetTextureResource( OutputResource ) && UpdateConstants( Wanted );
	if ( !bReady )
	{
		if ( !bLoggedRecordFailure )
		{
			bLoggedRecordFailure = true;
			LOG( LogAmbientOcclusion, Warning, "Ambient occlusion is skipped: the camera, the G-buffer or the GPU images are not usable" );
		}
		return false;
	}
	bLoggedRecordFailure = false;

	// 手放した定数バッファの解放（数回の記録のあと）
	for ( int32 Index = Retired.Num() - 1; Index >= 0; --Index )
	{
		if ( ++Retired[Index].Age >= RetireFrames )
		{
			ReleaseBuffers( Retired[Index].Buffers );
			Retired.RemoveAt( Index );
		}
	}

	// ① G-buffer の奥行き・法線を、遮蔽の計算の規約へ（同じ四角形を、2 つの描画先へ）
	if ( !GBuffer.UseForLighting( CommandList ) )
	{
		return false;
	}
	FOcclusionInputsConstants Inputs;
	Inputs.Right = FVector4( Camera.GetRight(), 0.0f );
	Inputs.Up = FVector4( Camera.GetUpVector(), 0.0f );
	Inputs.Forward = FVector4( Camera.GetForward(), 0.0f );
	Inputs.Range = FVector4( Camera.Near, Camera.Far, 0.0f, 0.0f );
	CommandList.ShaderConstants( EShaderStage::Pixel, InputsConstantSlot, Inputs );
	const float32 RectWidth = static_cast<float32>( Width );
	const float32 RectHeight = static_cast<float32>( Height );
	bool bDrawn = true;
	const TSharedPtr<CShader>* Pixels[2] = { &DepthPixel, &NormalPixel };
	const TSharedPtr<CRenderTarget>* Targets[2] = { &DepthTarget, &NormalTarget };
	for ( int32 Pass = 0; Pass < 2; ++Pass )
	{
		CommandList.UsePixelShader( *Pixels[Pass] );
		if ( CommandList.PushTarget( *Targets[Pass] ) )
		{
			CommandList.ShaderRect( 0.0f, 0.0f, RectWidth, RectHeight );
			CommandList.PopTarget();
		}
		else
		{
			bDrawn = false;
		}
	}
	CommandList.StopUsingPixelShader();
	if ( !bDrawn )
	{
		return false;
	}

	// ② 計算: 前処理 → 主処理 → ぼかし → RGBA へ広げる（1 回の記録。画像の状態の遷移は、実行側が間に入れる）
	TArray<FComputeTextureView> PrepassViews;
	PrepassViews.Add( FComputeTextureView { Depth, 0, 1 } );
	PrepassViews.Add( FComputeTextureView { Normal, 0, 1 } );
	for ( int32 Mip = 0; Mip < NAmbientOcclusion::MaxMips; ++Mip )
	{
		PrepassViews.Add( Mip < MipCount ? FComputeTextureView { Packed, static_cast<uint32>( Mip ), 1 } : FComputeTextureView() ); // 使わない段は空
	}
	const FComputeTextureView MainViews[] = { { Packed, 0, static_cast<uint32>( MipCount ) }, { Normal, 0, 1 }, { Table, 0, 1 }, { Raw, 0, 1 } };
	const FComputeTextureView FilterViews[] = { { Packed, 0, static_cast<uint32>( MipCount ) }, { Raw, 0, 1 }, { Filtered, 0, 1 } };
	const FComputeTextureView ExpandViews[] = { { Filtered, 0, 1 }, { OutputResource, 0, 1 } };
	const FBufferResourceHandle PrepassBuffers[] = { Current.Prepass };
	const FBufferResourceHandle MainBuffers[] = { Current.Main };
	const FBufferResourceHandle FilterBuffers[] = { Current.Filter };
	const FBufferResourceHandle ExpandBuffers[] = { ExpandConstants };
	const uint32 Groups8X = GetGroups( Width, 8 );
	const uint32 Groups8Y = GetGroups( Height, 8 );
	const uint32 Groups16X = GetGroups( Width, 16 ); // 主処理とぼかしは、1 つの群れが、16 画素四方を受け持つ
	const uint32 Groups16Y = GetGroups( Height, 16 );
	const FComputeDispatch Dispatches[] = {
		{ PrepassProgram, PrepassBuffers, Groups8X, Groups8Y, 1, {}, TArrayView<const FComputeTextureView>( PrepassViews.GetData(), PrepassViews.Num() ) },
		{ MainProgram, MainBuffers, Groups16X, Groups16Y, 1, {}, MainViews },
		{ FilterProgram, FilterBuffers, Groups16X, Groups16Y, 1, {}, FilterViews },
		{ ExpandProgram, ExpandBuffers, Groups8X, Groups8Y, 1, {}, ExpandViews },
	};
	return CommandList.Dispatch( Dispatches );
}
