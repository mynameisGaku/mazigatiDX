// SPDX-License-Identifier: MIT
#include "Library/Framework/Material/Material.h"

#include "Library/Core/Thread/GameThread.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Texture/DynamicTexture.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Material/MaterialHlsl.h"
#include "Library/Framework/Material/MaterialSceneConstants.h"
#include "Library/Framework/Material/Surface/Private/MaterialSurfaceSnapshotData.h"
#include "Library/Framework/Render/Draw/ShaderMeshSplit.h"
#include "Library/Framework/Render/Scene/Lighting/ModelSceneLighting.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneSurfaceDraw.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneSurfaceInputs.h"
#include "Library/Framework/Render/Mesh/ShaderMeshSnapshot.h"
#include "Library/Framework/Render/State/Lighting.h"
#include "Library/Framework/Render/State/RenderState3D.h"
#include "MazigatiEngineShaderSources.generated.h"

namespace
{
	// マテリアルのピクセルシェーダーをコンパイルする。3D のマテリアル（Surface・Particle）は、標準見た目の 3D の区間（Docs/R7_COLOR_SPACE.md）で使う版も作る
	// （生成する HLSL は、SCENE_LINEAR_OUTPUT で線形の光を書く）。自分で書いた HLSL は、SCENE_LINEAR_OUTPUT を扱わないので、版を作らない
	TSharedPtr<CShader> CompileMaterialPixel( const FMaterialProgram& Program, const FString& Source, FString& OutMessage )
	{
		// ガラスの生成ソースは常に線形で計算するので、同じバイト列を両方の描画経路へ渡す。
		if ( Program.bUsesGlassTransmission )
		{
			return CShader::CompileSceneLinearPixel( Source, "main", &OutMessage );
		}
		const bool bScene = ( Program.Domain == EMaterialDomain::Surface || Program.Domain == EMaterialDomain::Particle ) && !Program.bCustomHlsl;
		return bScene ? CShader::CompileWithSceneLinearVariant( EShaderStage::Pixel, Source, "main", &OutMessage ) : CShader::Compile( EShaderStage::Pixel, Source, "main", &OutMessage );
	}

	// HLSL の cbMaterialFrame（UI・Particle・PostProcess）
	struct FMaterialFrameConstants
	{
		FVector4 Time;
		FVector4 Rect;
		FVector4 State;
	};

	// 確定時に実際に束縛する画像を選び、その寿命を描画と一緒に保持する。
	bool BindImage( FDrawContext& Draw, int32 Slot, TSharedPtr<IImage> Image, FMaterialSurfaceSnapshotData* Capture, bool bCaptureCpuImages )
	{
		if ( !Image )
		{
			return true;
		}
		if ( Capture )
		{
			if ( const auto* Dynamic = bCaptureCpuImages ? dynamic_cast<const CDynamicTexture*>( Image.Get() ) : nullptr )
			{
				Image = Dynamic->CaptureCpuImageVersion();
				if ( !Image )
				{
					return false;
				}
			}
			Capture->Images.Add( Image );
		}
		Draw.ShaderTexture( Slot, Image->GetImageHandle() );
		return true;
	}

	FVector4 ToVector( const FColor32& Color )
	{
		return FVector4( static_cast<float32>( Color.r ) / 255.0f, static_cast<float32>( Color.g ) / 255.0f, static_cast<float32>( Color.b ) / 255.0f, static_cast<float32>( Color.a ) / 255.0f );
	}
}

FSubstrateLighting FMaterialSceneState::MakeSubstrateLighting() const
{
	FSubstrateLighting Lighting;
	Lighting.LightColor = LightColor;
	Lighting.SkyColor = SkyColor;
	Lighting.GroundColor = GroundColor;
	Lighting.AmbientColor = AmbientColor;
	Lighting.NumPointLights = NMath::Clamp( NumPointLights, 0, FSubstrateLighting::MaxPointLights );
	for ( int32 Index = 0; Index < Lighting.NumPointLights; ++Index )
	{
		Lighting.PointLights[Index] = PointLights[Index];
	}
	if ( EnvironmentMap && EnvironmentMap->GetEnvironment().IsValid() )
	{
		Lighting.Environment = &EnvironmentMap->GetEnvironment();
		Lighting.EnvironmentIntensity = EnvironmentIntensity;
	}
	return Lighting;
}

FString CMaterial::GetHlsl( const FMaterialHlslFeatures& Features ) const
{
	const FMaterialCompiled& Data = GetCompiled();
	return Data.Program.bValid ? NMaterialHlsl::Generate( Data.Program, Data.Definition.CustomHlsl, Features ) : FString();
}

TSharedPtr<CShader> CMaterial::FindLitPixel( const FMaterialHlslFeatures& Features, const FString& PrecompiledPath )
{
	FMaterialCompiled& Data = GetCompiled();
	const int32 Index = ( Features.bEnvironmentMap ? 1 : 0 ) + ( Features.bShadowMap ? 2 : 0 );
	if ( Index == 0 )
	{
		return Data.Pixel;
	}
	if ( !Data.bLitPixelsTried[Index] )
	{
		// シェーダーを作れるのは、メインスレッドだけ（ほかのスレッドでは、作ってあるものだけを使う）
		if ( !IsInGameThread() )
		{
			return TSharedPtr<CShader>();
		}
		Data.bLitPixelsTried[Index] = true;
		const FString Source = NMaterialHlsl::Generate( Data.Program, Data.Definition.CustomHlsl, Features ); // 描画に使う機能に合わせたソース。
		if ( Data.Program.bUsesGlassTransmission && !PrecompiledPath.IsEmpty() )
		{
			Data.LitPixels[Index] = CShader::LoadSceneLinearPixel( PrecompiledPath, Source );
			if ( Data.LitPixels[Index] )
			{
				return Data.LitPixels[Index];
			}
		}
		FString Message; // 同梱の版を使えないときは、従来どおりこの場でコンパイルする。
		Data.LitPixels[Index] = CompileMaterialPixel( Data.Program, Source, Message );
		if ( !Data.LitPixels[Index] )
		{
			FMaterialDiagnostic Diagnostic;
			Diagnostic.Severity = EMaterialSeverity::Error;
			Diagnostic.Message = FString( "the pixel shader that reads the environment map or the shadow map could not be compiled: " ) + Message;
			Data.ShaderDiagnostics.Add( Diagnostic );
		}
	}
	return Data.LitPixels[Index];
}

void CMaterial::Compile( const FMaterialDefinition& Definition, const FMaterialCapabilities& Capabilities )
{
	Compiled = MakeShared<FMaterialCompiled>();
	Compiled->Definition = Definition;
	Compiled->Capabilities = Capabilities;
	Compiled->Program = NMaterialCompiler::Compile( Definition, Capabilities );
	if ( Compiled->Program.bValid )
	{
		Compiled->Hlsl = NMaterialHlsl::Generate( Compiled->Program, Definition.CustomHlsl );
	}
}

TSharedPtr<CMaterial> CMaterial::Create( const FMaterialDefinition& Definition, const FMaterialCapabilities& Capabilities )
{
	TSharedPtr<CMaterial> Material( new CMaterial() );
	Material->Compile( Definition, Capabilities );
	const FMaterialProgram& Program = Material->Compiled->Program;
	for ( int32 Index = 0; Index < Program.Params.Num(); ++Index )
	{
		if ( !Program.Params[Index].IsFromParameterCollection() )
		{
			FValue Value;
			Value.Name = Program.Params[Index].Name;
			Value.Value = Program.Params[Index].Default;
			Material->Values.Add( Value );
		}
	}
	return Material;
}

TSharedPtr<CMaterial> CMaterial::CreateInstance( const TSharedPtr<CMaterial>& Parent )
{
	if ( !Parent )
	{
		return TSharedPtr<CMaterial>();
	}
	TSharedPtr<CMaterial> Material( new CMaterial() );
	Material->Parent = Parent;
	return Material;
}

bool CMaterial::Reload( const FMaterialDefinition& Definition )
{
	if ( Parent )
	{
		return false;
	}
	const FMaterialProgram OldProgram = Compiled->Program;
	const TArray<FValue> OldValues = Values;
	const FMaterialCapabilities Capabilities = Compiled->Capabilities;
	// 作ってあったシェーダーの版（場面の画像を読む版も）を、覚えておく
	const bool bHadBaseShaders = Compiled->bShadersOk; // 場面の画像を読まない版も準備していたか。
	const bool bHadMaskedShadow = Compiled->MaskedShadowPixel.IsValid(); // Reload前に準備済みだった影の版。
	bool bHadLitPixels[4];
	for ( int32 Index = 0; Index < 4; ++Index )
	{
		bHadLitPixels[Index] = Compiled->LitPixels[Index].IsValid();
	}
	Compile( Definition, Capabilities );
	// 作り直す前に、シェーダーを作ってあったなら、同じ版を、ここ（メインスレッド）で作り直す。
	// ほかのスレッドで記録する描画は、シェーダーを作れないので、ここで作らないと、環境マップ・影を読まなくなる
	if ( IsInGameThread() && ( !bHadBaseShaders || PrepareShaders() ) )
	{
		for ( int32 Index = 1; Index < 4; ++Index )
		{
			if ( bHadLitPixels[Index] )
			{
				FMaterialHlslFeatures Features;
				Features.bEnvironmentMap = ( Index & 1 ) != 0;
				Features.bShadowMap = ( Index & 2 ) != 0;
				PrepareSurfaceShaderVariant( Features );
			}
		}
	}
	// 同じ名前・同じ型の値を、引き継ぐ
	Values.Empty();
	const FMaterialProgram& Program = Compiled->Program;
	for ( int32 Index = 0; Index < Program.Params.Num(); ++Index )
	{
		const FMaterialParamSlot& Slot = Program.Params[Index];
		if ( Slot.IsFromParameterCollection() )
		{
			continue;
		}
		FValue Value;
		Value.Name = Slot.Name;
		Value.Value = Slot.Default;
		const FMaterialParamSlot* Old = OldProgram.FindParam( Slot.Name );
		const FValue* Previous = FindValue( OldValues, Slot.Name );
		if ( Old != nullptr && Old->Type == Slot.Type && Previous != nullptr )
		{
			Value.Value = Previous->Value;
		}
		Values.Add( Value );
	}
	++Revision;
	LastError.Empty();
	if ( bHadMaskedShadow && IsInGameThread() && Program.OpacityCutoff >= 0.0f )
	{
		PrepareMaskedShadowShader();
	}
	return true;
}

CMaterial::FValue* CMaterial::FindValue( TArray<FValue>& Items, const FString& Name )
{
	for ( int32 Index = 0; Index < Items.Num(); ++Index )
	{
		if ( Items[Index].Name == Name )
		{
			return &Items[Index];
		}
	}
	return nullptr;
}

const CMaterial::FValue* CMaterial::FindValue( const TArray<FValue>& Items, const FString& Name ) const
{
	for ( int32 Index = 0; Index < Items.Num(); ++Index )
	{
		if ( Items[Index].Name == Name )
		{
			return &Items[Index];
		}
	}
	return nullptr;
}

TArray<FMaterialDiagnostic> CMaterial::GetDiagnostics() const
{
	const FMaterialCompiled& Data = GetCompiled();
	TArray<FMaterialDiagnostic> All = Data.Program.Diagnostics;
	All.Append( Data.ShaderDiagnostics );
	return All;
}

// ---- パラメーター --------------------------------------------------------------------------------
bool CMaterial::SetScalar( const FString& Name, float32 Value )
{
	const FMaterialParamSlot* Slot = GetProgram().FindParam( Name );
	if ( Slot == nullptr || Slot->Type != EMaterialValueType::Float )
	{
		return false;
	}
	FValue* Existing = FindValue( Values, Name );
	if ( Existing == nullptr )
	{
		FValue Added;
		Added.Name = Name;
		Values.Add( Added );
		Existing = &Values.Last();
	}
	Existing->Value = FVector4( Value, 0.0f, 0.0f, 0.0f );
	return true;
}

bool CMaterial::SetVector( const FString& Name, const FVector4& Value )
{
	const FMaterialParamSlot* Slot = GetProgram().FindParam( Name );
	if ( Slot == nullptr || NMaterial::NumComponents( Slot->Type ) < 2 )
	{
		return false;
	}
	FValue* Existing = FindValue( Values, Name );
	if ( Existing == nullptr )
	{
		FValue Added;
		Added.Name = Name;
		Values.Add( Added );
		Existing = &Values.Last();
	}
	Existing->Value = Value;
	return true;
}

bool CMaterial::SetTexture( const FString& Name, const TSharedPtr<IImage>& Image )
{
	bool bFound = false;
	const TArray<FMaterialTextureSlot>& Slots = GetProgram().Textures;
	for ( int32 Index = 0; Index < Slots.Num(); ++Index )
	{
		bFound = bFound || ( Slots[Index].Source == EMaterialTextureSource::Parameter && Slots[Index].Name == Name );
	}
	if ( !bFound )
	{
		return false;
	}
	for ( int32 Index = 0; Index < Textures.Num(); ++Index )
	{
		if ( Textures[Index].Name == Name )
		{
			Textures[Index].Image = Image;
			return true;
		}
	}
	FTextureValue Added;
	Added.Name = Name;
	Added.Image = Image;
	Textures.Add( Added );
	return true;
}

bool CMaterial::FindEffectiveValue( const FMaterialParamSlot& Slot, FVector4& OutValue ) const
{
	if ( const FValue* Own = FindValue( Values, Slot.Name ) )
	{
		OutValue = Own->Value;
		return true;
	}
	if ( Parent )
	{
		return Parent->FindEffectiveValue( Slot, OutValue );
	}
	OutValue = Slot.Default;
	return true;
}

TSharedPtr<IImage> CMaterial::FindEffectiveTexture( const FString& Name ) const
{
	for ( int32 Index = 0; Index < Textures.Num(); ++Index )
	{
		if ( Textures[Index].Name == Name && Textures[Index].Image )
		{
			return Textures[Index].Image;
		}
	}
	return Parent ? Parent->FindEffectiveTexture( Name ) : TSharedPtr<IImage>();
}

bool CMaterial::GetScalar( const FString& Name, float32& OutValue ) const
{
	const FMaterialParamSlot* Slot = GetProgram().FindParam( Name );
	FVector4 Value;
	if ( Slot == nullptr || Slot->Type != EMaterialValueType::Float || !FindEffectiveValue( *Slot, Value ) )
	{
		return false;
	}
	OutValue = Value.x;
	return true;
}

bool CMaterial::GetVector( const FString& Name, FVector4& OutValue ) const
{
	const FMaterialParamSlot* Slot = GetProgram().FindParam( Name );
	return Slot != nullptr && NMaterial::NumComponents( Slot->Type ) >= 2 && FindEffectiveValue( *Slot, OutValue );
}

bool CMaterial::ResetParameter( const FString& Name )
{
	if ( !Parent )
	{
		return false;
	}
	for ( int32 Index = 0; Index < Values.Num(); ++Index )
	{
		if ( Values[Index].Name == Name )
		{
			Values.RemoveAt( Index );
			return true;
		}
	}
	for ( int32 Index = 0; Index < Textures.Num(); ++Index )
	{
		if ( Textures[Index].Name == Name )
		{
			Textures.RemoveAt( Index );
			return true;
		}
	}
	return false;
}

void CMaterial::ClearOverrides()
{
	if ( Parent )
	{
		Values.Empty();
		Textures.Empty();
	}
}

bool CMaterial::IsOverridden( const FString& Name ) const
{
	if ( !Parent )
	{
		return false;
	}
	if ( FindValue( Values, Name ) != nullptr )
	{
		return true;
	}
	for ( int32 Index = 0; Index < Textures.Num(); ++Index )
	{
		if ( Textures[Index].Name == Name )
		{
			return true;
		}
	}
	return false;
}

void CMaterial::LoadTextures( CAssetSubsystem& Assets )
{
	if ( Parent )
	{
		Parent->LoadTextures( Assets );
	}
	const TArray<FMaterialTextureSlot>& Slots = GetProgram().Textures;
	for ( int32 Index = 0; Index < Slots.Num(); ++Index )
	{
		const FMaterialTextureSlot& Slot = Slots[Index];
		if ( Slot.Source != EMaterialTextureSource::Parameter || Slot.DefaultPath.IsEmpty() || ( !Parent && FindEffectiveTexture( Slot.Name ) ) )
		{
			continue;
		}
		if ( !Parent )
		{
			const TSharedPtr<CTexture> Texture = Slot.MipMode == ETextureMipMode::LinearData ? Assets.LoadTextureData( Slot.DefaultPath ) : Assets.LoadTexture( Slot.DefaultPath );
			if ( Texture )
			{
				SetTexture( Slot.Name, Texture );
			}
		}
	}
}

bool CMaterial::EvaluateCpu( const FMaterialEvalContext& Input, TArray<FVector4>& OutValues ) const
{
	FMaterialEvalContext Context = Input;
	BuildParamBlock( Context.ParamValues );
	return NMaterialEval::Evaluate( GetProgram(), Context, OutValues );
}

// ---- コレクション --------------------------------------------------------------------------------
void CMaterial::BindParameterCollection( const TSharedPtr<CMaterialParameterCollection>& ParameterCollection )
{
	if ( !ParameterCollection )
	{
		return;
	}
	for ( int32 Index = 0; Index < ParameterCollections.Num(); ++Index )
	{
		if ( ParameterCollections[Index]->GetName() == ParameterCollection->GetName() )
		{
			ParameterCollections[Index] = ParameterCollection;
			return;
		}
	}
	ParameterCollections.Add( ParameterCollection );
}

TSharedPtr<CMaterialParameterCollection> CMaterial::FindParameterCollection( const FString& ParameterCollectionName ) const
{
	for ( int32 Index = 0; Index < ParameterCollections.Num(); ++Index )
	{
		if ( ParameterCollections[Index]->GetName() == ParameterCollectionName )
		{
			return ParameterCollections[Index];
		}
	}
	if ( ParameterCollectionResolver )
	{
		TSharedPtr<CMaterialParameterCollection> Found = ParameterCollectionResolver( ParameterCollectionName );
		if ( Found )
		{
			return Found;
		}
	}
	return Parent ? Parent->FindParameterCollection( ParameterCollectionName ) : TSharedPtr<CMaterialParameterCollection>();
}

void CMaterial::BuildParamBlock( TArray<FVector4>& OutBlock ) const
{
	const FMaterialProgram& Program = GetProgram();
	OutBlock.Empty();
	OutBlock.SetNum( NMath::Max( 1, Program.Params.Num() ), FVector4( 0.0f, 0.0f, 0.0f, 0.0f ) );
	for ( int32 Index = 0; Index < Program.Params.Num(); ++Index )
	{
		const FMaterialParamSlot& Slot = Program.Params[Index];
		FVector4 Value = Slot.Default;
		if ( Slot.IsFromParameterCollection() )
		{
			const TSharedPtr<CMaterialParameterCollection> ParameterCollection = FindParameterCollection( Slot.ParameterCollection );
			if ( ParameterCollection )
			{
				ParameterCollection->TryGet( Slot.Name, Value );
			}
		}
		else
		{
			FindEffectiveValue( Slot, Value );
		}
		OutBlock[Slot.Index] = Value;
	}
}

// ---- GPU ----------------------------------------------------------------------------------------
bool CMaterial::Fail( const FString& Message )
{
	LastError = Message;
	return false;
}

bool CMaterial::PrepareShaders()
{
	FMaterialCompiled& Data = GetCompiled();
	if ( Data.bShadersTried )
	{
		return Data.bShadersOk;
	}
	if ( !IsInGameThread() )
	{
		return false;
	}
	Data.bShadersTried = true;
	if ( !Data.Program.bValid )
	{
		return false;
	}
	auto Report = [&]( EMaterialSeverity Severity, const FString& Message )
	{
		FMaterialDiagnostic Diagnostic;
		Diagnostic.Severity = Severity;
		Diagnostic.Message = Message;
		Data.ShaderDiagnostics.Add( Diagnostic );
	};
	if ( !Data.Capabilities.bPixelShaders )
	{
		Report( EMaterialSeverity::Info, "this backend cannot run pixel shaders: the material is not drawn" );
		return false;
	}
	FString Message;
	Data.Pixel = CompileMaterialPixel( Data.Program, Data.Hlsl, Message );
	if ( !Data.Pixel )
	{
		Report( EMaterialSeverity::Error, FString( "the pixel shader could not be compiled: " ) + Message );
		return false;
	}
	if ( Data.Program.Domain == EMaterialDomain::Surface && !PrepareSurfaceVertexShader() )
	{
		return false;
	}
	Data.bShadersOk = true;
	return true;
}

bool CMaterial::PrepareSurfaceVertexShader()
{
	FMaterialCompiled& Data = GetCompiled(); // インスタンスが共有する頂点シェーダーと準備状態。
	if ( Data.bSurfaceVertexTried )
	{
		return Data.Vertex.IsValid();
	}
	if ( !IsInGameThread() )
	{
		return false;
	}
	Data.bSurfaceVertexTried = true;
	FString Message; // 頂点シェーダーのコンパイルが失敗したときの理由。
	Data.Vertex = CShader::Compile( EShaderStage::Vertex, NMaterialHlsl::GetSurfaceVertexSource( Data.Program ), "main", &Message );
	if ( !Data.Vertex )
	{
		Data.ShaderDiagnostics.Add( FMaterialDiagnostic{ EMaterialSeverity::Error, FString( "the surface vertex shader could not be compiled: " ) + Message } );
	}
	return Data.Vertex.IsValid();
}

bool CMaterial::PrepareMaskedShadowShader()
{
	if ( !IsInGameThread() )
	{
		return false;
	}
	FMaterialCompiled& Data = GetCompiled(); // インスタンス同士でシェーダーだけを共有する。
	if ( Data.bMaskedShadowTried )
	{
		return Data.MaskedShadowPixel.IsValid();
	}
	if ( !Data.Capabilities.bPixelShaders )
	{
		return false;
	}
	const FString Source = NMaterialHlsl::GetMaskedSurfaceDepthPixelSource( Data.Program ); // 切り抜きグラフ以外は空。
	if ( Source.IsEmpty() )
	{
		return false;
	}
	Data.bMaskedShadowTried = true;
	FString Message; // コンパイルの失敗理由を既存の診断に残す。
	Data.MaskedShadowPixel = CShader::Compile( EShaderStage::Pixel, Source, "main", &Message );
	if ( !Data.MaskedShadowPixel )
	{
		return Fail( FString( "the masked shadow shader could not be compiled: " ) + Message );
	}
	LastError.Empty();
	return true;
}

bool CMaterial::PrepareShaders( const FMaterialHlslFeatures& Features )
{
	if ( !PrepareShaders() )
	{
		return false;
	}
	if ( !NMaterialHlsl::UsesSceneLighting( GetProgram() ) )
	{
		return true;
	}
	return FindLitPixel( Features ).IsValid();
}

bool CMaterial::PrepareSurfaceShaderVariant( const FMaterialHlslFeatures& Features, const FString& PrecompiledPath )
{
	const FMaterialCompiled& Data = GetCompiled(); // 材質の種類と、描画先が許可するシェーダーを調べる。
	if ( Data.Program.Domain != EMaterialDomain::Surface )
	{
		return false;
	}
	if ( !Data.Capabilities.bPixelShaders || !NMaterialHlsl::UsesSceneLighting( Data.Program ) || ( !Features.bEnvironmentMap && !Features.bShadowMap ) )
	{
		return PrepareShaders();
	}
	return Data.Program.bValid && PrepareSurfaceVertexShader() && FindLitPixel( Features, PrecompiledPath ).IsValid();
}

bool CMaterial::IsReady() const
{
	const FMaterialCompiled& Data = GetCompiled(); // 場面の画像の有無を問わず、用意された描画の組があれば準備済み。
	return Data.bShadersOk || ( Data.Vertex && ( Data.LitPixels[1] || Data.LitPixels[2] || Data.LitPixels[3] ) );
}

bool CMaterial::BindTextures( FDrawContext& Draw, const TSharedPtr<IImage>& Scene, const TSharedPtr<IImage>& Depth, FMaterialSurfaceSnapshotData* Capture, bool bCaptureCpuImages ) const
{
	const TArray<FMaterialTextureSlot>& Slots = GetProgram().Textures;
	for ( int32 Index = 0; Index < Slots.Num(); ++Index )
	{
		const FMaterialTextureSlot& Slot = Slots[Index];
		TSharedPtr<IImage> Image;
		switch ( Slot.Source )
		{
		case EMaterialTextureSource::SceneColor:
			Image = Scene;
			break;
		case EMaterialTextureSource::SceneDepth:
			Image = Depth;
			break;
		default:
			Image = FindEffectiveTexture( Slot.Name );
			break;
		}
		if ( !BindImage( Draw, Slot.Register, MoveTemp( Image ), Capture, bCaptureCpuImages ) )
		{
			return false;
		}
	}
	return true;
}

void CMaterial::UnbindTextures( FDrawContext& Draw ) const
{
	const TArray<FMaterialTextureSlot>& Slots = GetProgram().Textures;
	for ( int32 Index = 0; Index < Slots.Num(); ++Index )
	{
		Draw.StopUsingShaderTexture( Slots[Index].Register );
	}
}

bool CMaterial::DrawRect( FDrawContext& Draw, float32 X, float32 Y, float32 Width, float32 Height, const FColor32& Tint, const FMaterialFrameState& State )
{
	const EMaterialDomain Domain = GetDomain();
	if ( Domain != EMaterialDomain::UI && Domain != EMaterialDomain::Particle )
	{
		return Fail( "DrawRect is for UI and Particle materials" );
	}
	if ( !IsValid() || !PrepareShaders() )
	{
		return Fail( "the material has errors or its shaders are not available" );
	}
	if ( Width <= 0.0f || Height <= 0.0f )
	{
		return false;
	}
	TArray<FVector4> Block;
	BuildParamBlock( Block );
	FMaterialFrameConstants Frame;
	Frame.Time = FVector4( State.Time, State.DeltaTime, State.NearPlane, State.FarPlane );
	Frame.Rect = FVector4( Width, Height, 0.0f, 0.0f );
	Frame.State = FVector4( State.Hover, State.Press, State.Value, State.Enabled );
	FMaterialCompiled& Data = GetCompiled();
	Draw.ShaderConstants( EShaderStage::Pixel, 4, Block.GetData(), Block.Num() * static_cast<int32>( sizeof( FVector4 ) ) );
	Draw.ShaderConstants( EShaderStage::Pixel, 5, Frame );
	BindTextures( Draw, TSharedPtr<IImage>(), TSharedPtr<IImage>() );
	Draw.UsePixelShader( Data.Pixel );
	const bool bOk = Draw.ShaderRect( X, Y, Width, Height, Tint );
	Draw.StopUsingPixelShader();
	UnbindTextures( Draw );
	LastError.Empty();
	return bOk;
}

bool CMaterial::BeginParticles( FDrawContext& Draw, const FMaterialFrameState& State ) const
{
	// 並列に記録されるので、ここでは、状態を変えない（シェーダーは、先に PrepareShaders で作っておく）
	if ( GetDomain() != EMaterialDomain::Particle || !IsValid() || !IsReady() )
	{
		return false;
	}
	TArray<FVector4> Block;
	BuildParamBlock( Block );
	FMaterialFrameConstants Frame;
	Frame.Time = FVector4( State.Time, State.DeltaTime, State.NearPlane, State.FarPlane );
	Frame.Rect = FVector4( 1.0f, 1.0f, 0.0f, 0.0f );
	Frame.State = FVector4( State.Hover, State.Press, State.Value, State.Enabled );
	const FMaterialCompiled& Data = GetCompiled();
	Draw.ShaderConstants( EShaderStage::Pixel, 4, Block.GetData(), Block.Num() * static_cast<int32>( sizeof( FVector4 ) ) );
	Draw.ShaderConstants( EShaderStage::Pixel, 5, Frame );
	BindTextures( Draw, TSharedPtr<IImage>(), TSharedPtr<IImage>() );
	Draw.UsePixelShader( Data.Pixel );
	return true;
}

bool CMaterial::DrawParticleQuad( FDrawContext& Draw, const FDrawQuad3DData& Quad, const FMaterialParticleState& Particle ) const
{
	return Draw.ShaderQuad3D( Quad, FVector4( Particle.Life, Particle.Age, Particle.Random, Particle.Speed ) );
}

void CMaterial::EndParticles( FDrawContext& Draw ) const
{
	Draw.StopUsingPixelShader();
	UnbindTextures( Draw );
}

bool CMaterial::DrawPostProcess( FDrawContext& Draw, float32 X, float32 Y, float32 Width, float32 Height, const TSharedPtr<IImage>& Scene, const TSharedPtr<IImage>& Depth, const FMaterialFrameState& State )
{
	if ( GetDomain() != EMaterialDomain::PostProcess )
	{
		return Fail( "DrawPostProcess is for PostProcess materials" );
	}
	if ( !IsValid() || !PrepareShaders() )
	{
		return Fail( "the material has errors or its shaders are not available" );
	}
	if ( !Scene || Width <= 0.0f || Height <= 0.0f )
	{
		return Fail( "a PostProcess material needs the scene image and a rectangle with a size" );
	}
	TArray<FVector4> Block;
	BuildParamBlock( Block );
	FMaterialFrameConstants Frame;
	Frame.Time = FVector4( State.Time, State.DeltaTime, State.NearPlane, State.FarPlane );
	Frame.Rect = FVector4( Width, Height, 0.0f, 0.0f );
	Frame.State = FVector4( State.Hover, State.Press, State.Value, State.Enabled );
	FMaterialCompiled& Data = GetCompiled();

	// 全体にかける効果なので、奥行きは比べない。画像の外を読む所は、端の色を伸ばす
	FDepthState NoDepth;
	NoDepth.bTestDepth = false;
	NoDepth.bWriteDepth = false;
	Draw.Depth( NoDepth );
	Draw.Filter( EDrawFilter::Bilinear );
	Draw.TextureAddress( EDrawTextureAddress::Clamp );
	Draw.ShaderConstants( EShaderStage::Pixel, 4, Block.GetData(), Block.Num() * static_cast<int32>( sizeof( FVector4 ) ) );
	Draw.ShaderConstants( EShaderStage::Pixel, 5, Frame );
	BindTextures( Draw, Scene, Depth );
	Draw.UsePixelShader( Data.Pixel );
	const bool bOk = Draw.ShaderRect( X, Y, Width, Height );
	Draw.StopUsingPixelShader();
	UnbindTextures( Draw );
	LastError.Empty();
	return bOk;
}

bool CMaterial::BeginSurface( FDrawContext& Draw, const FMaterialSceneState& Scene )
{
	return RecordSurface( Draw, Scene, nullptr, false );
}

bool CMaterial::RecordSurface( FDrawContext& Draw, const FMaterialSceneState& Scene, FMaterialSurfaceSnapshotData* Capture, bool bCaptureCpuImages, const TSharedPtr<CShader>& PixelOverride )
{
	if ( GetDomain() != EMaterialDomain::Surface )
	{
		return Fail( "BeginSurface is for Surface materials" );
	}
	if ( !IsValid() )
	{
		return Fail( "the material has errors or its shaders are not available" );
	}
	FMaterialCompiled& Data = GetCompiled(); // シェーダーとパラメーターの配置を持つ材質の版。
	// 場面にある画像の組み合わせに合う版を選ぶ。先に準備してあれば、その版をそのまま使う。
	FMaterialHlslFeatures Features;
	const bool bReflectionAtlas = Data.Program.bUsesGlassTransmission && !Scene.EnvironmentMap && Scene.ReflectionAtlas && Scene.ReflectionAtlas->GetImageHandle().IsValid(); // 静的な全周画像がある場合はその指定を保つ。
	if ( NMaterialHlsl::UsesSceneLighting( Data.Program ) )
	{
		Features.bEnvironmentMap = bReflectionAtlas || ( Scene.EnvironmentMap && Scene.EnvironmentMap->GetTexture() && Scene.EnvironmentMap->GetEnvironment().IsValid() );
		Features.bShadowMap = Scene.ShadowMap && Scene.ShadowMap->GetTarget();
	}
	if ( !Data.Vertex && !PrepareShaders() )
	{
		return Fail( "the material has errors or its shaders are not available" );
	}
	TSharedPtr<CShader> Pixel = PixelOverride ? PixelOverride : FindLitPixel( Features ); // 頂点と組み合わせて使う画素シェーダー。
	if ( !Pixel )
	{
		// 画像を読む版を用意できなければ、画像を読まない版で描く。
		if ( !PrepareShaders() )
		{
			return Fail( "the material has errors or its shaders are not available" );
		}
		Features = FMaterialHlslFeatures();
		Pixel = Data.Pixel;
	}

	TArray<FVector4> Block;
	BuildParamBlock( Block );
	FMaterialSceneConstants Constants;
	Constants.ViewProjection = Scene.ViewProjection;
	Constants.LightDirection = FVector4( Scene.LightDirection, 0.0f );
	Constants.CameraPosition = FVector4( Scene.CameraPosition, 1.0f );
	Constants.Time = FVector4( Scene.Time, Scene.NearPlane, Scene.FarPlane, 0.0f );
	const int32 NumPointLights = NMath::Clamp( Scene.NumPointLights, 0, FSubstrateLighting::MaxPointLights );
	Constants.LightColor = FVector4( Scene.LightColor, static_cast<float32>( NumPointLights ) );
	Constants.SkyColor = FVector4( Scene.SkyColor, 0.0f );
	Constants.GroundColor = FVector4( Scene.GroundColor, 0.0f );
	Constants.AmbientColor = FVector4( Scene.AmbientColor, 0.0f );
	for ( int32 Index = 0; Index < FSubstrateLighting::MaxPointLights; ++Index )
	{
		const bool bUsed = Index < NumPointLights;
		Constants.PointLightPositions[Index] = bUsed ? FVector4( Scene.PointLights[Index].Position, Scene.PointLights[Index].Radius ) : FVector4( 0.0f, 0.0f, 0.0f, 0.0f );
		Constants.PointLightColors[Index] = bUsed ? FVector4( Scene.PointLights[Index].Color, Scene.PointLights[Index].Intensity - 1.0f ) : FVector4( 0.0f, 0.0f, 0.0f, 0.0f );
	}

	Constants.ReflectionOrigin = FVector4( Scene.ReflectionOrigin, Scene.bCaptureGlassReflection ? 1.0f : 0.0f );
	if ( Features.bEnvironmentMap )
	{
		Constants.Environment = bReflectionAtlas ? FVector4( static_cast<float32>( Scene.ReflectionAtlas->GetDesc().Width / 3 ), static_cast<float32>( Scene.ReflectionAtlas->GetDesc().Height / 2 ), 0.0f, Scene.EnvironmentIntensity ) : FVector4( static_cast<float32>( FSubstrateEnvironment::LevelWidth ), static_cast<float32>( FSubstrateEnvironment::LevelHeight ), static_cast<float32>( FSubstrateEnvironment::NumLevels ), Scene.EnvironmentIntensity );
	}
	if ( Features.bShadowMap )
	{
		Constants.ShadowViewProjection = Scene.ShadowMap->GetViewProjection();
		Constants.ShadowOptions = FVector4( static_cast<float32>( Scene.ShadowMap->GetSize() ), Scene.ShadowMap->DepthBias, Scene.ShadowMap->GetNormalOffset(), 0.0f );
	}
	// 後ろの不透明な物までの距離（OpaqueThickness）を読むマテリアルだけが使う。深度の画像が、描く先と同じ大きさでなくても、画素の位置を、大きさの比で合わせる
	const auto DepthImage = Scene.OpaqueDepthImage ? Scene.OpaqueDepthImage : ( Scene.OpaqueDepth ? Scene.OpaqueDepth->GetTarget() : TSharedPtr<CRenderTarget>() ); // ビューが持つ深度または呼び出し元が描いた深度。
	const auto* Depth = DepthImage ? &DepthImage->GetDesc() : nullptr; // 元の解像度と値の形式。
	const bool bOpaqueDepth = Data.Program.bUsesOpaqueDepth && Depth && DepthImage->GetImageHandle().IsValid() && Depth->Format == ERenderTargetFormat::Float32 && Depth->Channels == 1 && Depth->MultiSamples <= 1 && Scene.ViewportWidth > 0 && Scene.ViewportHeight > 0;
	if ( Data.Program.bUsesGlassTransmission )
	{
		const auto* Color = Scene.OpaqueColor ? &Scene.OpaqueColor->GetDesc() : nullptr; // 合成先を読む事故や、色と深度の画素ずれを避けるための入力。
		if ( !bOpaqueDepth || !Scene.OpaqueColor || !Scene.OpaqueColor->GetImageHandle().IsValid() || Color->Format != ERenderTargetFormat::Float16 || Color->Channels != 4 || Color->MultiSamples > 1 || Color->Width != Scene.ViewportWidth || Color->Height != Scene.ViewportHeight || Depth->Width != Color->Width || Depth->Height != Color->Height )
		{
			return Fail( "GlassTransmission requires a separate RGBA16F background color copy and opaque depth at the view size" );
		}
	}
	Constants.CameraForward = FVector4( Scene.CameraForward, Scene.bOrthographic ? 1.0f : 0.0f );
	const bool bCurrentGlass = bOpaqueDepth && Scene.GlassDepthImage; // 水の手前の境界または描画するガラスの層。
	const bool bPreviousGlass = bOpaqueDepth && !Data.Program.bUsesGlassTransmission && Scene.PreviousGlassDepthImage; // 一つ前に描いた奥のガラス。
	const auto ValidLayer = [&]( const TSharedPtr<CRenderTarget>& Image )
	{
		const auto& Desc = Image->GetDesc(); // 描画先と一対一の画素を使う。
		return Image->GetImageHandle().IsValid() && Desc.Width == Scene.ViewportWidth && Desc.Height == Scene.ViewportHeight && Desc.Format == ERenderTargetFormat::Float32 && Desc.Channels == 1 && Desc.MultiSamples <= 1;
	};
	if ( ( bCurrentGlass && !ValidLayer( Scene.GlassDepthImage ) ) || ( bPreviousGlass && !ValidLayer( Scene.PreviousGlassDepthImage ) ) )
	{
		return Fail( "invalid glass layer depth image" );
	}
	if ( bOpaqueDepth )
	{
		Constants.WaterDepthRange = FVector4( Scene.WaterDepthRange.x, Scene.WaterDepthRange.y, 0.0f, 0.0f );
		Constants.OpaqueDepth = FVector4( 1.0f, static_cast<float32>( Depth->Width ) / static_cast<float32>( Scene.ViewportWidth ), static_cast<float32>( Depth->Height ) / static_cast<float32>( Scene.ViewportHeight ), ( bCurrentGlass ? 1.0f : 0.0f ) + ( bPreviousGlass ? 2.0f : 0.0f ) );
	}
	Draw.ShaderConstants( EShaderStage::Vertex, 4, Constants );
	Draw.ShaderConstants( EShaderStage::Pixel, 4, Constants );
	Draw.ShaderConstants( EShaderStage::Pixel, 6, Block.GetData(), Block.Num() * static_cast<int32>( sizeof( FVector4 ) ) );
	if ( NMaterialHlsl::UsesWorldPositionOffset( Data.Program ) )
	{
		// 頂点を動かす量も、パラメーターで変わる（頂点シェーダーも、同じ置き場 b6 を読む）
		Draw.ShaderConstants( EShaderStage::Vertex, 6, Block.GetData(), Block.Num() * static_cast<int32>( sizeof( FVector4 ) ) );
	}
	if ( !BindTextures( Draw, TSharedPtr<IImage>(), TSharedPtr<IImage>(), Capture, bCaptureCpuImages ) )
	{
		return Fail( "could not capture a Surface texture version" );
	}
	if ( Features.bEnvironmentMap && !BindImage( Draw, NMaterialHlsl::GetEnvironmentRegister( Data.Program ), bReflectionAtlas ? TSharedPtr<IImage>( Scene.ReflectionAtlas ) : TSharedPtr<IImage>( Scene.EnvironmentMap->GetTexture() ), Capture, !bReflectionAtlas && bCaptureCpuImages ) )
	{
		return Fail( "could not capture the environment texture version" );
	}
	if ( Features.bShadowMap )
	{
		BindImage( Draw, NMaterialHlsl::GetShadowRegister( Data.Program, Features ), Scene.ShadowMap->GetTarget(), Capture, false );
	}
	if ( Data.Program.bUsesOpaqueDepth )
	{
		// 宣言した画像は、必ず置く（深度の画像が無いときは、外しておく。シェーダーは、g_OpaqueDepth.x が 0 なら、読まない）
		BindImage( Draw, NMaterialHlsl::GetOpaqueDepthRegister( Data.Program, Features ), bOpaqueDepth ? DepthImage : TSharedPtr<IImage>(), Capture, false );
	}
	if ( bPreviousGlass && !BindImage( Draw, NMaterialHlsl::GetOpaqueDepthRegister( Data.Program, Features ) + 1, Scene.PreviousGlassDepthImage, Capture, false ) )
	{
		return Fail( "the previous glass layer could not be bound" );
	}
	if ( bCurrentGlass && !BindImage( Draw, NMaterialHlsl::GetOpaqueDepthRegister( Data.Program, Features ) + 2, Scene.GlassDepthImage, Capture, false ) )
	{
		return Fail( "the glass depth image could not be bound" );
	}
	if ( Data.Program.bUsesGlassTransmission && !BindImage( Draw, NMaterialHlsl::GetOpaqueColorRegister( Data.Program, Features ), Scene.OpaqueColor, Capture, false ) )
	{
		return Fail( "could not bind background color for GlassTransmission" );
	}
	Draw.UseVertexShader( Data.Vertex );
	Draw.UsePixelShader( Pixel );
	LastError.Empty();
	return true;
}

bool CMaterial::ConfigureModelSceneSurface( FModelSceneSurfaceDraw& Out ) const
{
	ESceneDrawClass Class; // 定義で指定された不透明度の扱い。
	if ( !NMaterialSurfaceBlend::TryGetDrawClass( GetDefinition().SurfaceBlend, Class ) )
	{
		return false;
	}
	const FMaterialProgram& Program = GetProgram(); // 生成したシェーダーが必要とする画像を反映する。
	if ( Class != ESceneDrawClass::Translucent && ( Program.bUsesOpaqueDepth || Program.bUsesGlassTransmission ) )
	{
		return false;
	}
	Out.Class = Class;
	Out.bNeedsOpaqueDepth = Program.bUsesOpaqueDepth;
	Out.bNeedsBackgroundColor = Program.bUsesGlassTransmission;
	return true;
}

bool CMaterial::DrawSurfaceMesh( FDrawContext& Draw, const FShaderMeshSnapshot& Geometry, const FMatrix4x4& World, const FColor32& Tint, bool bPlanarGlass )
{
	FMaterialObjectConstants Object; // 通常の Surface と同じ定数配置。
	Object.World = World;
	Object.Color = ToVector( Tint );
	Object.Options = FVector4( 0.0f, 0.0f, bPlanarGlass ? 1.0f : 0.0f, 0.0f );
	return Draw.ShaderConstants( EShaderStage::Vertex, 5, Object ) && Draw.ShaderConstants( EShaderStage::Pixel, 5, Object ) && Draw.PrimitiveShader3D( Geometry );
}

bool CMaterial::DrawSurfaceMesh( FDrawContext& Draw, const FShaderVertex3D* Vertices, int32 NumVertices, const uint16* Indices, int32 NumIndices, const FMatrix4x4& World, const FColor32& Tint )
{
	FMaterialObjectConstants Object;
	Object.World = World;
	Object.Color = ToVector( Tint );
	Object.Options = FVector4( 0.0f, 0.0f, 0.0f, 0.0f );
	Draw.ShaderConstants( EShaderStage::Vertex, 5, Object );
	Draw.ShaderConstants( EShaderStage::Pixel, 5, Object );
	// 1 つの命令に収まらない大きなメッシュ（地形・水面の格子）は、分けて描く
	return NShaderMeshSplit::DrawTriangles( Draw, Vertices, NumVertices, Indices, NumIndices );
}

bool CMaterial::RecordBoundModelSurface( FDrawContext& Draw, const FModelSceneSurfaceInputs& Inputs, TArrayView<const FShaderMeshSnapshot> Meshes, const FMatrix4x4& World, float32 Opacity )
{
	if ( !IsInGameThread() || Meshes.IsEmpty() || !( Opacity > 0.0f && Opacity <= 1.0f ) )
	{
		return false;
	}
	FMaterialCompiled& Data = GetCompiled(); // 同じ定義を使う個体で画素シェーダーを共有する。
	const bool bStandard = Inputs.bWriteGBuffer || Inputs.ModelLighting; // 標準材質はフェードも同じ Forward 版で処理する。
	const bool bFade = !bStandard && Opacity < 1.0f; // 通常の Surface のソースと同梱シェーダーはそのまま利用する。
	if ( bFade && !Data.bModelFadeShaderTried )
	{
		Data.bModelFadeShaderTried = true;
		FString Reason; // 不透明度を掛ける版のコンパイル結果。
		const FString Source = FString( "#define main MatBoundSurface\n" ) + Data.Hlsl + "\n" + NEngineShaderSources::Material_ModelSurfaceFade; // 切り抜きを評価した後で、残った画素の不透明度に掛ける。
		Data.ModelFadePixel = CompileMaterialPixel( Data.Program, Source, Reason );
		if ( !Data.ModelFadePixel )
		{
			return Fail( Reason );
		}
	}
	if ( bFade && !Data.ModelFadePixel )
	{
		return false;
	}

	TSharedPtr<CShader> Pixel = bFade ? Data.ModelFadePixel : nullptr; // 通常の特殊材質は既存の版を選ばせる。
	const int32 ListSlot = Data.Program.Textures.Num(); // 材質画像の直後。全段を使用中なら全灯を評価する。
	const bool bUseList = Inputs.ModelLighting && Inputs.ModelLighting->GetLightList() && ListSlot < NDrawShader::NumTextureStages;
	if ( bStandard )
	{
		const int32 Variant = Inputs.bWriteGBuffer ? 0 : bUseList ? 2 : 1; // 出力先とライト一覧の有無ごとに共有する。
		if ( !Data.bModelSurfaceTried[Variant] )
		{
			Data.bModelSurfaceTried[Variant] = true;
			const FString Lighting = Inputs.bWriteGBuffer ? FString() : CModelSceneLighting::GetLightingSource( bUseList, ListSlot ); // G-buffer への書き込みは照明前に行う。
			const FString Source = NMaterialHlsl::GenerateModelSurface( Data.Program, Lighting ); // 材質グラフの同じ入力を使用する。
			FString Reason; // コンパイル失敗の詳細。
			Data.ModelSurfacePixels[Variant] = CShader::Compile( EShaderStage::Pixel, Source, "main", &Reason );
			if ( !Data.ModelSurfacePixels[Variant] )
			{
				return Fail( Reason );
			}
		}
		Pixel = Data.ModelSurfacePixels[Variant];
		if ( !Pixel || !PrepareSurfaceVertexShader() )
		{
			return false;
		}
	}

	FMaterialSceneState Scene; // ビューとカメラ、合成先、既存の Surface 照明を共有する。
	Scene.SetCamera( Inputs.Camera, Inputs.Viewport );
	Scene.OpaqueColor = Inputs.BackgroundColor;
	Scene.OpaqueDepthImage = Inputs.OpaqueDepth;
	if ( !bStandard )
	{
		// 専用の Forward 材質だけが少数灯の定数を必要とする。標準材質はビューの配列を共有する。
		if ( Inputs.Ambient )
		{
			Scene.AmbientColor = FVector3( Inputs.Ambient->r, Inputs.Ambient->g, Inputs.Ambient->b );
		}
		Scene.LightColor = FVector3::Zero;
		bool bHasDirection = false; // Surface の平行光はビューの最初の一灯を使う。
		for ( const FLight& Light : Inputs.Lights )
		{
			const FVector3 Color( Light.Diffuse.r, Light.Diffuse.g, Light.Diffuse.b ); // ビューで指定した光の色。
			if ( Light.Type == EDrawLightType::Directional && !bHasDirection )
			{
				Scene.LightDirection = Light.Direction;
				Scene.LightColor = Color;
				bHasDirection = true;
			}
			else if ( Light.Type == EDrawLightType::Point && Scene.NumPointLights < FSubstrateLighting::MaxPointLights )
			{
				Scene.PointLights[Scene.NumPointLights++] = FSubstratePointLight{ Light.Position, Color, Light.Range, 1.0f };
			}
		}
	}
	if ( !RecordSurface( Draw, Scene, nullptr, false, Pixel ) )
	{
		return false;
	}
	if ( bUseList && !Draw.ShaderTexture( ListSlot, Inputs.ModelLighting->GetLightList() ) )
	{
		return false;
	}

	FMaterialObjectConstants Object; // 元の頂点色を保ち、モデルの不透明度は画素側で一度だけ使う。
	Object.World = World;
	Object.Color = FVector4( 1.0f );
	Object.Options = FVector4( 0.0f, Opacity, 0.0f, 0.0f );
	if ( !Draw.ShaderConstants( EShaderStage::Vertex, 5, Object ) || !Draw.ShaderConstants( EShaderStage::Pixel, 5, Object ) )
	{
		return false;
	}
	for ( const FShaderMeshSnapshot& Mesh : Meshes )
	{
		if ( !Draw.PrimitiveShader3D( Mesh ) )
		{
			return false;
		}
	}
	if ( bUseList )
	{
		Draw.StopUsingShaderTexture( ListSlot );
	}
	EndSurface( Draw );
	return true;
}

void CMaterial::EndSurface( FDrawContext& Draw )
{
	Draw.StopUsingVertexShader();
	Draw.StopUsingPixelShader();
	UnbindTextures( Draw );
	// 場面の画像（環境マップ・影のマップ）を置いたかもしれない段も、外す（マテリアルの画像の、すぐあとの 2 つ）
	const FMaterialProgram& Program = GetProgram();
	if ( NMaterialHlsl::UsesSceneLighting( Program ) )
	{
		Draw.StopUsingShaderTexture( Program.Textures.Num() );
		Draw.StopUsingShaderTexture( Program.Textures.Num() + 1 );
	}
	if ( Program.bUsesOpaqueDepth )
	{
		// 後ろの不透明な物の深度の画像は、環境マップ・影のマップの次の段（光を計算しなければ、マテリアルの画像のすぐあと）
		const int32 First = Program.Textures.Num() + ( NMaterialHlsl::UsesSceneLighting( Program ) ? 2 : 0 ); // 環境と影を両方使う版で到達する深度の段。
		Draw.StopUsingShaderTexture( First );
		Draw.StopUsingShaderTexture( First + 1 ); // ガラスの背景色と、一つ前の層の深度は同じ段を使う。
		Draw.StopUsingShaderTexture( First + 2 ); // 今回の層の深度。
	}
}

void FMaterialSceneState::SetCamera( const FCamera& Camera, const FCameraViewport& Viewport )
{
	ViewProjection = Camera.GetViewMatrix() * Camera.GetProjectionMatrix( Viewport );
	CameraPosition = Camera.Position;
	NearPlane = Camera.Near;
	FarPlane = Camera.Far;
	CameraForward = Camera.GetForward();
	bOrthographic = Camera.Projection == ECameraProjection::Orthographic;
	ViewportWidth = Viewport.Width;
	ViewportHeight = Viewport.Height;
}

FMaterialSurfaceSnapshot CMaterial::CreateSurfaceSnapshot( const FMaterialSceneState& Scene )
{
	return CaptureSurface( Scene, false );
}

FMaterialSurfaceSnapshot CMaterial::CreateSurfaceSnapshotWithCpuImageVersions( const FMaterialSceneState& Scene )
{
	return CaptureSurface( Scene, true );
}

FMaterialSurfaceSnapshot CMaterial::CaptureSurface( const FMaterialSceneState& Scene, bool bCaptureCpuImages )
{
	FMaterialSurfaceSnapshot Snapshot; // 失敗時は元の材質へ参照しない未作成の値。
	if ( !IsInGameThread() )
	{
		return Snapshot;
	}
	FDrawBuffer Begin; // 既存のSurface記録から全定数と画像の番号を固定する。
	FDrawContext BeginDraw( Begin ); // HLSLや定数の別実装を作らない。
	TSharedPtr<FMaterialSurfaceSnapshotData> Data = MakeShared<FMaterialSurfaceSnapshotData>(); // 捕捉に成功した所有だけを公開する。
	if ( !RecordSurface( BeginDraw, Scene, Data.Get(), bCaptureCpuImages ) )
	{
		return Snapshot;
	}
	FDrawBuffer End; // 同じ材質の解除命令を固定する。
	FDrawContext EndDraw( End ); // 確定後に元のProgramを参照しないための解除値。
	EndSurface( EndDraw );
	Data->BeginWords = MoveTemp( Begin.Words );
	Data->EndWords = MoveTemp( End.Words );
	Data->Blend = GetDefinition().SurfaceBlend;
	const FMaterialCompiled& Ready = GetCompiled(); // この時点の完成済みシェーダーを保持する。
	if ( Ready.Vertex )
	{
		Data->Shaders.Add( Ready.Vertex );
	}
	if ( Ready.Pixel )
	{
		Data->Shaders.Add( Ready.Pixel );
	}
	for ( const TSharedPtr<CShader>& Variant : Ready.LitPixels )
	{
		if ( Variant )
		{
			Data->Shaders.Add( Variant );
		}
	}
	Snapshot.Data = MoveTemp( Data );
	return Snapshot;
}
