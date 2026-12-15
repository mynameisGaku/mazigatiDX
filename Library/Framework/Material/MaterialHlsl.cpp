// SPDX-License-Identifier: MIT
#include "MazigatiEngineShaderSources.generated.h"
#include "MaterialHlsl.h"

#include "Library/Framework/Material/MaterialSubstrate.h"

namespace
{
	const char* TypeName( EMaterialValueType Type )
	{
		switch ( Type )
		{
		case EMaterialValueType::Float2:
			return "float2";
		case EMaterialValueType::Float3:
			return "float3";
		case EMaterialValueType::Float4:
			return "float4";
		default:
			return "float";
		}
	}

	// 浮動小数点の定数（HLSL では、小数点がないと整数になるので、必ず小数点を付ける）
	FString Literal( float32 Value )
	{
		FString Text = FString::Printf( "%.9g", static_cast<double>( Value ) );
		if ( !Text.Contains( "." ) && !Text.Contains( "e" ) && !Text.Contains( "E" ) && !Text.Contains( "n" ) )
		{
			Text += ".0";
		}
		return Text;
	}

	FString ConstantExpression( const FMaterialInstruction& Instruction )
	{
		const int32 N = NMaterial::NumComponents( Instruction.Type );
		const float32 Components[4] = { Instruction.Constant.x, Instruction.Constant.y, Instruction.Constant.z, Instruction.Constant.w };
		if ( N <= 1 )
		{
			return Literal( Components[0] );
		}
		FString Text = FString( TypeName( Instruction.Type ) ) + "( ";
		for ( int32 Index = 0; Index < N; ++Index )
		{
			Text += Literal( Components[Index] );
			Text += Index + 1 < N ? ", " : " )";
		}
		return Text;
	}

	const char* SwizzleLetters = "xyzw";

	FString ParamExpression( const FMaterialParamSlot& Slot )
	{
		const int32 N = NMaterial::NumComponents( Slot.Type );
		FString Text = FString::Printf( "g_Params[%d].", Slot.Index );
		for ( int32 Index = 0; Index < N; ++Index )
		{
			Text += SwizzleLetters[Index];
		}
		return Text;
	}

	FString InputExpression( EMaterialInput Input, EMaterialDomain Domain )
	{
		switch ( Input )
		{
		case EMaterialInput::Uv:
			return "i.Uv";
		case EMaterialInput::Time:
			return "g_Time.x";
		case EMaterialInput::Size:
			return "g_Rect.xy";
		case EMaterialInput::Hover:
			return "g_State.x";
		case EMaterialInput::Press:
			return "g_State.y";
		case EMaterialInput::Value:
			return "g_State.z";
		case EMaterialInput::Enabled:
			return "g_State.w";
		case EMaterialInput::VertexColor:
			return "i.Color";
		case EMaterialInput::WorldPosition:
			return "i.World";
		case EMaterialInput::LocalPosition:
			return "i.LocalPosition";
		case EMaterialInput::LocalNormal:
			return "( dot( i.LocalNormal, i.LocalNormal ) > 1.0e-12 ? normalize( i.LocalNormal ) : float3( 0, 1, 0 ) )";
		case EMaterialInput::WorldNormal:
			return "normalize( i.Normal )";
		case EMaterialInput::ParticleLife:
			return "i.Particle.x";
		case EMaterialInput::ParticleAge:
			return "i.Particle.y";
		case EMaterialInput::ParticleRandom:
			return "i.Particle.z";
		case EMaterialInput::ParticleSpeed:
			return "i.Particle.w";
		case EMaterialInput::WorldTangent:
			return "SubstrateTangent( normalize( i.Normal ), i.World, i.Uv )";
		case EMaterialInput::WorldBitangent:
			return "SubstrateBitangent( normalize( i.Normal ), i.World, i.Uv )";
		case EMaterialInput::OpaqueThickness:
			return "MatOpaqueThickness( i.Position, i.World )";
		default:
			( void ) Domain;
			return "normalize( g_CameraPosition.xyz - i.World )";
		}
	}

	FString UnaryExpression( EMaterialUnary Operation, const FString& A )
	{
		switch ( Operation )
		{
		case EMaterialUnary::Abs:
			return "abs( " + A + " )";
		case EMaterialUnary::Saturate:
			return "saturate( " + A + " )";
		case EMaterialUnary::OneMinus:
			return "( 1.0 - " + A + " )";
		case EMaterialUnary::Negate:
			return "( -" + A + " )";
		case EMaterialUnary::Sin:
			return "sin( " + A + " )";
		case EMaterialUnary::Cos:
			return "cos( " + A + " )";
		case EMaterialUnary::Frac:
			return "frac( " + A + " )";
		case EMaterialUnary::Floor:
			return "floor( " + A + " )";
		case EMaterialUnary::Ceil:
			return "ceil( " + A + " )";
		case EMaterialUnary::Sqrt:
			return "sqrt( " + A + " )";
		case EMaterialUnary::Length:
			return "length( " + A + " )";
		default:
			return "normalize( " + A + " )";
		}
	}

	FString BinaryExpression( EMaterialBinary Operation, const FString& A, const FString& B )
	{
		switch ( Operation )
		{
		case EMaterialBinary::Add:
			return "( " + A + " + " + B + " )";
		case EMaterialBinary::Subtract:
			return "( " + A + " - " + B + " )";
		case EMaterialBinary::Multiply:
			return "( " + A + " * " + B + " )";
		case EMaterialBinary::Divide:
			return "( " + A + " / " + B + " )";
		case EMaterialBinary::Min:
			return "min( " + A + ", " + B + " )";
		case EMaterialBinary::Max:
			return "max( " + A + ", " + B + " )";
		case EMaterialBinary::Power:
			return "pow( " + A + ", " + B + " )";
		case EMaterialBinary::Mod:
			return "MatMod( " + A + ", " + B + " )";
		case EMaterialBinary::Step:
			return "step( " + A + ", " + B + " )";
		case EMaterialBinary::Dot:
			return "dot( " + A + ", " + B + " )";
		default:
			return "distance( " + A + ", " + B + " )";
		}
	}

	FString Name( int32 Index )
	{
		return FString::Printf( "v%d", Index );
	}

	// 補助の関数（ノイズなど）。CPU の MaterialEval と、同じ計算
	const char* Helpers = NEngineShaderSources::Material_Helpers;

	const char* FrameDeclarations = NEngineShaderSources::Material_FrameDeclarations;

	const char* DepthHelper = NEngineShaderSources::Material_DepthHelper;

	const char* SurfaceDeclarations = NEngineShaderSources::Material_SurfaceDeclarations;

	// 場面の光を、Substrate の関数へ渡す形にする関数（cbScene から。影のマップがあれば、影も読む）
	FString LightingFunctions( const FMaterialHlslFeatures& Features )
	{
		FString Text;
		if ( Features.bShadowMap )
		{
			// 影: 光から見た深度（影のマップ）と比べる。まわりの 4 x 4 個を、なめらかに重み付けして、境目をぼかす。マップの外は、光が届く
			Text += NEngineShaderSources::Material_ShadowFunction;
		}
		Text += NEngineShaderSources::Material_LightingStart;
		Text += Features.bShadowMap ? "\tlighting.Shadow = MatShadow( world, normal );\n" : "\tlighting.Shadow = 1.0;\n";
		Text += NEngineShaderSources::Material_LightingEnd;
		return Text;
	}

	// フルの評価: 層ごとに、SubstrateShadeSlab（MaterialSubstrate.cpp の HLSL）で陰影を計算して、重みで足す（DefaultLit は、層 1 つ）
	FString SubstrateFullShading( const FMaterialProgram& Program )
	{
		FString Text;
		Text += "\tSubstrateGeometry geometry;\n";
		Text += "\tgeometry.Normal = normalize( i.Normal );\n";
		Text += "\tgeometry.Tangent = SubstrateTangent( geometry.Normal, i.World, i.Uv );\n";
		Text += "\tgeometry.ToLight = -g_LightDirection.xyz;\n";
		Text += Program.bUsesGlassTransmission ? "\tgeometry.ToCamera = g_CameraForward.w > 0.5 ? -g_CameraForward.xyz : g_CameraPosition.xyz - i.World;\n" : "\tgeometry.ToCamera = g_CameraPosition.xyz - i.World;\n";
		Text += "\tgeometry.Position = i.World;\n";
		Text += "\tSubstrateLighting lighting = MatLighting( i.World, geometry.Normal );\n";
		Text += "\tSubstrateSlab slab;\n";
		Text += "\tfloat3 color = ( float3 )0.0;\n";
		for ( int32 Index = 0; Index < Program.SubstrateSlabs.Num(); ++Index )
		{
			const FMaterialSubstrateSlab& Slab = Program.SubstrateSlabs[Index];
			// 色の欄（基本色・発光・表面下の色）は MAT_COLOR を通す（標準見た目の 3D の区間の版では、線形の光へ直す。Helpers.hlsli）
			auto Set = [&]( const char* Member, int32 FieldIndex, bool bColor = false )
			{
				const FString Value = Name( Slab.Fields[FieldIndex] );
				Text += FString( "\tslab." ) + Member + " = " + ( bColor ? FString( "MAT_COLOR( " ) + Value + " )" : Value ) + ";\n";
			};
			Set( "BaseColor", NMaterialSlabField::BaseColor, true );
			Set( "F0", NMaterialSlabField::F0 );
			Set( "Roughness", NMaterialSlabField::Roughness );
			Set( "Metallic", NMaterialSlabField::Metallic );
			Set( "Emissive", NMaterialSlabField::Emissive, true );
			Set( "ClearCoat", NMaterialSlabField::ClearCoat );
			Set( "ClearCoatRoughness", NMaterialSlabField::ClearCoatRoughness );
			Set( "Subsurface", NMaterialSlabField::Subsurface, true );
			Set( "Anisotropy", NMaterialSlabField::Anisotropy );
			Set( "ThinFilm", NMaterialSlabField::ThinFilm );
			Set( "Normal", NMaterialSlabField::Normal );
			Text += "\tslab.Throughput = " + ( Slab.Throughput >= 0 ? Name( Slab.Throughput ) : FString( "( float3 )1.0" ) ) + ";\n";
			Text += "\tslab.DiffuseScale = " + ( Slab.DiffuseScale >= 0 ? Name( Slab.DiffuseScale ) : FString( "( float3 )1.0" ) ) + ";\n";
			Text += "\tcolor += " + Name( Slab.Weight ) + " * SubstrateShadeSlab( slab, geometry, lighting );\n";
		}
		if ( const FMaterialOutputValue* Transmission = Program.FindOutput( "Transmission" ) )
		{
			// HDR背景はすでに線形光。反射にそのまま足してから、被覆率を出力する。
			Text += "\tcolor += " + Name( Transmission->Value ) + ";\n";
		}
		const FMaterialOutputValue* Opacity = Program.FindOutput( "Opacity" );
		Text += "\treturn float4( color, " + ( Opacity != nullptr ? Name( Opacity->Value ) : FString( "1.0" ) ) + " );\n";
		return Text;
	}

	// Surface の陰影の本文（フルの評価か、簡略版: 平行光 1 つの、拡散・鏡面・クリアコート・発光）
	FString SurfaceShading( const FMaterialProgram& Program )
	{
		if ( NMaterialHlsl::UsesSceneLighting( Program ) )
		{
			return SubstrateFullShading( Program );
		}
		auto Out = [&]( const char* Pin ) -> FString
		{
			const FMaterialOutputValue* Output = Program.FindOutput( Pin );
			return Output != nullptr ? Name( Output->Value ) : FString( "0.0" );
		};
		FString Text;
		if ( Program.Shading == EMaterialShading::Unlit )
		{
			Text += "\treturn float4( MAT_COLOR( " + Out( "Emissive" ) + " ), " + Out( "Opacity" ) + " );\n";
			return Text;
		}
		const bool bSubstrate = Program.Shading == EMaterialShading::Substrate;
		Text += "\tfloat3 baseColor = MAT_COLOR( " + Out( "BaseColor" ) + " );\n";
		Text += "\tfloat3 emissive = MAT_COLOR( " + Out( "Emissive" ) + " );\n";
		Text += "\tfloat opacity = " + Out( "Opacity" ) + ";\n";
		Text += "\tfloat roughness = saturate( " + Out( "Roughness" ) + " );\n";
		Text += "\tfloat metallic = saturate( " + Out( "Metallic" ) + " );\n";
		if ( bSubstrate )
		{
			Text += "\tfloat3 f0Color = " + Out( "F0" ) + ";\n";
			Text += "\tfloat clearCoat = saturate( " + Out( "ClearCoat" ) + " );\n";
			Text += "\tfloat clearCoatRoughness = saturate( " + Out( "ClearCoatRoughness" ) + " );\n";
		}
		else
		{
			Text += "\tfloat3 f0Color = ( float3 )( 0.08 * " + Out( "Specular" ) + " );\n";
		}
		Text += "\tfloat3 ownNormal = " + Out( "Normal" ) + ";\n";
		Text += "\tfloat3 N = normalize( dot( ownNormal, ownNormal ) > 1.0e-12 ? ownNormal : i.Normal );\n";
		Text += "\tfloat3 L = -normalize( g_LightDirection.xyz );\n";
		Text += "\tfloat3 V = normalize( g_CameraPosition.xyz - i.World );\n";
		Text += "\tfloat3 H = normalize( L + V );\n";
		Text += "\tfloat ndl = saturate( dot( N, L ) );\n";
		Text += "\tfloat shininess = exp2( 10.0 * ( 1.0 - roughness ) + 1.0 );\n";
		Text += "\tfloat3 diffuseColor = baseColor * ( 1.0 - metallic );\n";
		Text += "\tfloat3 f0 = lerp( f0Color, baseColor, metallic );\n";
		Text += "\tfloat specularTerm = pow( saturate( dot( N, H ) ), shininess ) * ndl * ( 1.0 - roughness * 0.5 );\n";
		Text += "\tfloat3 color = diffuseColor * ( ndl * 0.85 + 0.15 ) + f0 * specularTerm + emissive;\n";
		if ( bSubstrate )
		{
			// クリアコート: 下の層を少し暗くして、上に、白い鏡面の層を足す
			Text += "\tfloat coatShininess = exp2( 10.0 * ( 1.0 - clearCoatRoughness ) + 1.0 );\n";
			Text += "\tfloat coatSpecular = pow( saturate( dot( N, H ) ), coatShininess ) * ndl;\n";
			Text += "\tcolor = color * ( 1.0 - 0.04 * clearCoat ) + ( float3 )( coatSpecular * clearCoat * 0.6 );\n";
		}
		Text += "\treturn float4( color, opacity );\n";
		return Text;
	}
}

FString NMaterialHlsl::GetSurfaceVertexSource()
{
	return FString( SurfaceDeclarations ) + NEngineShaderSources::Material_SurfaceVertex;
}

bool NMaterialHlsl::UsesWorldPositionOffset( const FMaterialProgram& Program )
{
	return Program.bValid && Program.Domain == EMaterialDomain::Surface && Program.bUsesWorldPositionOffset && !Program.bCustomHlsl && Program.FindOutput( "WorldPositionOffset" ) != nullptr;
}

FString NMaterialHlsl::GetSurfaceDepthPixelSource()
{
	return FString( SurfaceDeclarations ) + NEngineShaderSources::Material_SurfaceDepthPixel;
}

bool NMaterialHlsl::UsesSceneLighting( const FMaterialProgram& Program )
{
	return Program.Domain == EMaterialDomain::Surface && Program.Shading != EMaterialShading::Unlit && Program.bFullSubstrate && !Program.SubstrateSlabs.IsEmpty() && !Program.bCustomHlsl;
}

int32 NMaterialHlsl::GetEnvironmentRegister( const FMaterialProgram& Program )
{
	return Program.Textures.Num();
}

int32 NMaterialHlsl::GetShadowRegister( const FMaterialProgram& Program, const FMaterialHlslFeatures& Features )
{
	return Program.Textures.Num() + ( Features.bEnvironmentMap ? 1 : 0 );
}

int32 NMaterialHlsl::GetOpaqueDepthRegister( const FMaterialProgram& Program, const FMaterialHlslFeatures& Features )
{
	return Program.Textures.Num() + ( Features.bEnvironmentMap ? 1 : 0 ) + ( Features.bShadowMap ? 1 : 0 );
}

int32 NMaterialHlsl::GetOpaqueColorRegister( const FMaterialProgram& Program, const FMaterialHlslFeatures& Features )
{
	return GetOpaqueDepthRegister( Program, Features ) + 1;
}

FString NMaterialHlsl::GetSurfaceSceneDepthPixelSource()
{
	return FString( SurfaceDeclarations ) + NEngineShaderSources::Material_SurfaceSceneDepthPixel;
}

// 命令を、1 つずつ、変数にする。Needed が null なら全部、あれば印の付いた命令だけ（頂点シェーダーの出力に要る命令）
static FString EmitInstructions( const FMaterialProgram& Program, const TArray<bool>* Needed, bool bVertexStage )
{
	FString Source;
	for ( int32 Index = 0; Index < Program.Code.Num(); ++Index )
	{
		if ( Needed != nullptr && !( *Needed )[Index] )
		{
			continue;
		}
		const FMaterialInstruction& Instruction = Program.Code[Index];
		FString Expression;
		switch ( Instruction.Op )
		{
		case EMaterialOp::Const:
			Expression = ConstantExpression( Instruction );
			break;
		case EMaterialOp::Param:
			Expression = ParamExpression( Program.Params[Instruction.Slot] );
			break;
		case EMaterialOp::Input:
			Expression = InputExpression( static_cast<EMaterialInput>( Instruction.Sub ), Program.Domain );
			break;
		case EMaterialOp::Unary:
			Expression = UnaryExpression( static_cast<EMaterialUnary>( Instruction.Sub ), Name( Instruction.A ) );
			break;
		case EMaterialOp::Binary:
			Expression = BinaryExpression( static_cast<EMaterialBinary>( Instruction.Sub ), Name( Instruction.A ), Name( Instruction.B ) );
			break;
		case EMaterialOp::Ternary:
		{
			const FString A = Name( Instruction.A );
			const FString B = Name( Instruction.B );
			const FString C = Name( Instruction.C );
			switch ( static_cast<EMaterialTernary>( Instruction.Sub ) )
			{
			case EMaterialTernary::Lerp:
				Expression = "lerp( " + A + ", " + B + ", " + C + " )";
				break;
			case EMaterialTernary::Clamp:
				Expression = "clamp( " + A + ", " + B + ", " + C + " )";
				break;
			default:
				Expression = "smoothstep( " + A + ", " + B + ", " + C + " )";
				break;
			}
			break;
		}
		case EMaterialOp::Splat:
			Expression = FString::Printf( "( %s )%s", TypeName( Instruction.Type ), *Name( Instruction.A ) );
			break;
		case EMaterialOp::Append:
			Expression = FString( TypeName( Instruction.Type ) ) + "( " + Name( Instruction.A ) + ", " + Name( Instruction.B ) + " )";
			break;
		case EMaterialOp::Mask:
		{
			Expression = Name( Instruction.A ) + ".";
			for ( int32 Component = 0; Component < Instruction.NumSwizzle; ++Component )
			{
				Expression += SwizzleLetters[Instruction.Swizzle[Component]];
			}
			break;
		}
		case EMaterialOp::Sample:
			Expression = FString::Printf( "g_Tex%d.Sample( g_Sampler, %s )", Program.Textures[Instruction.Slot].Register, *Name( Instruction.A ) );
			break;
		case EMaterialOp::SampleTiled:
			Expression = FString::Printf( "g_Tex%d.SampleGrad( g_Sampler, frac( %s ), ddx( %s ), ddy( %s ) )", Program.Textures[Instruction.Slot].Register, *Name( Instruction.A ), *Name( Instruction.A ), *Name( Instruction.A ) );
			break;
		case EMaterialOp::SceneDepth:
			Expression = FString::Printf( "MatLinearDepth( g_Tex%d.Sample( g_Sampler, %s ).r )", Program.Textures[Instruction.Slot].Register, *Name( Instruction.A ) );
			break;
		case EMaterialOp::Noise:
			Expression = "MatNoise( " + Name( Instruction.A ) + " )";
			break;
		case EMaterialOp::Noise3D:
			// 頂点シェーダーには、画素の大きさが無いので、細部を弱めない
			if ( Instruction.B >= 0 )
			{
				const FString Layers = Name( Instruction.B );
				Expression = FString( bVertexStage ? "MatNoise3DFractal( " : "MatNoise3DFractalFiltered( " ) + Name( Instruction.A ) + ", " + Layers + ".x, " + Layers + ".y, " + Layers + ".z )";
			}
			else
			{
				Expression = ( bVertexStage ? "MatNoise3DGradient( " + Name( Instruction.A ) + " ).x" : "MatNoise3DFiltered( " + Name( Instruction.A ) + " )" );
			}
			break;
		case EMaterialOp::Noise3DNormal:
			if ( Instruction.C >= 0 )
			{
				const FString Layers = Name( Instruction.C );
				Expression = "MatNoise3DNormalFractal( " + Name( Instruction.A ) + ", i.LocalNormal, " + Name( Instruction.B ) + ", g_World, i.Normal, " + Layers + ".x, " + Layers + ".y, " + Layers + ".z )";
			}
			else
			{
				Expression = "MatNoise3DNormal( " + Name( Instruction.A ) + ", i.LocalNormal, " + Name( Instruction.B ) + ", g_World, i.Normal )";
			}
			break;
		case EMaterialOp::TravelingWaves:
		{
			const FString A = Name( Instruction.A );
			const FString B = Name( Instruction.B );
			const FString C = Name( Instruction.C );
			Expression = "MatTravelingWaves( " + A + ".xyz, " + A + ".w, " + B + ".x, " + B + ".y, " + B + ".z, " + C + ".x, " + C + ".y, " + B + ".w, " + C + ".z, " + Name( Instruction.D ) + " )";
			break;
		}
		case EMaterialOp::GlassTransmission:
			Expression = "MatGlassTransmission( i, " + Name( Instruction.A ) + ", " + Name( Instruction.B ) + ", " + Name( Instruction.C ) + ", " + Name( Instruction.D ) + " )";
			break;
		case EMaterialOp::LocalNormalToWorld:
			Expression = "MatTransformLocalNormal( " + Name( Instruction.A ) + ", g_World, i.Normal )";
			break;
		}
		// Splat は、( float3 )v のように、スカラーからの型の変換。式の中の優先順位が、まぎれないように、括弧で包む
		Source += FString::Printf( "\t%s %s = %s;\n", TypeName( Instruction.Type ), *Name( Index ), *Expression );
	}
	return Source;
}

// 色と影で同じグラフの命令・入力・資源の配置を生成する。
static FString GeneratePixel( const FMaterialProgram& Program, const FString& CustomBody, const FMaterialHlslFeatures& Features, bool bShadowDepth, const FString* ModelLighting = nullptr )
{
	FString Source = "// Generated by the material system. Domain: ";
	Source += NMaterial::ToString( Program.Domain );
	Source += "\n";
	const bool bSurface = Program.Domain == EMaterialDomain::Surface;

	// 宣言: 画像・パラメーター・フレームの定数・入力
	for ( int32 Index = 0; Index < Program.Textures.Num(); ++Index )
	{
		Source += FString::Printf( "Texture2D g_Tex%d : register( t%d );\n", Program.Textures[Index].Register, Program.Textures[Index].Register );
	}
	Source += FString::Printf( "cbuffer cbMaterialParams : register( b%d )\n{\n\tfloat4 g_Params[%d];\n};\n", bSurface ? 6 : 4, Program.Params.Num() > 0 ? Program.Params.Num() : 1 );
	const bool bMasked = bSurface && Program.OpacityCutoff >= 0.0f; // 切り抜き材質だけ専用の入口を生成する。
	if ( bMasked )
	{
		Source += "#define MATERIAL_MASKED\n";
	}
	if ( bShadowDepth || ( ModelLighting && bMasked ) )
	{
		Source += "#define MATERIAL_CUTOFF " + Literal( Program.OpacityCutoff ) + "\n";
	}
	Source += bSurface ? SurfaceDeclarations : FrameDeclarations;
	if ( Program.bUsesGlassTransmission )
	{
		// ガラスはHDRの不透明シーンを読み、常に線形の光として合成する。
		Source += "#ifndef SCENE_LINEAR_OUTPUT\n#define SCENE_LINEAR_OUTPUT 1\n#endif\n#define SUBSTRATE_GLASS_TRANSMISSION 1\n";
	}
	Source += Helpers;
	const bool bLit = !ModelLighting && !bShadowDepth && NMaterialHlsl::UsesSceneLighting( Program );
	// 接線・従接線を読むマテリアルも、Substrate の関数（画素の接線を作る関数）を使う
	bool bUsesTangent = false;
	for ( int32 Index = 0; Index < Program.Code.Num(); ++Index )
	{
		const FMaterialInstruction& Instruction = Program.Code[Index];
		bUsesTangent = bUsesTangent || ( Instruction.Op == EMaterialOp::Input && ( Instruction.Sub == static_cast<uint8>( EMaterialInput::WorldTangent ) || Instruction.Sub == static_cast<uint8>( EMaterialInput::WorldBitangent ) ) );
	}
	if ( bLit )
	{
		// 場面の画像は、マテリアルの画像のすぐあとの段に、環境マップ・影のマップの順で置く
		if ( Features.bEnvironmentMap )
		{
			Source += FString::Printf( "Texture2D g_EnvironmentMap : register( t%d );\n#define SUBSTRATE_ENVIRONMENT_MAP g_EnvironmentMap\n", NMaterialHlsl::GetEnvironmentRegister( Program ) );
		}
		if ( Features.bShadowMap )
		{
			Source += FString::Printf( "Texture2D g_ShadowMap : register( t%d );\n", NMaterialHlsl::GetShadowRegister( Program, Features ) );
		}
	}
	if ( bSurface && Program.bUsesOpaqueDepth && !Program.bCustomHlsl )
	{
		// 後ろの不透明な物の深度の画像（CMaterialSceneDepth）は、環境マップ・影のマップの、次の段
		const FMaterialHlslFeatures LitFeatures = bLit ? Features : FMaterialHlslFeatures();
		Source += FString::Printf( "Texture2D g_OpaqueDepthMap : register( t%d );\n", NMaterialHlsl::GetOpaqueDepthRegister( Program, LitFeatures ) );
		Source += FString::Printf( "Texture2D g_GlassDepthMap : register( t%d );\n", NMaterialHlsl::GetOpaqueDepthRegister( Program, LitFeatures ) + 2 );
		if ( !Program.bUsesGlassTransmission )
		{
			Source += FString::Printf( "Texture2D g_PreviousGlassDepthMap : register( t%d );\n", NMaterialHlsl::GetOpaqueDepthRegister( Program, LitFeatures ) + 1 );
		}
		Source += NEngineShaderSources::Material_OpaqueDepth;
	}
	if ( bLit || ( ModelLighting && !ModelLighting->IsEmpty() ) || ( bSurface && bUsesTangent && !Program.bCustomHlsl ) )
	{
		Source += NMaterialSubstrate::GetHlslFunctions();
	}
	if ( bLit )
	{
		Source += LightingFunctions( Features );
	}
	if ( Program.bUsesGlassTransmission )
	{
		Source += FString::Printf( "Texture2D g_OpaqueColorMap : register( t%d );\n", NMaterialHlsl::GetOpaqueColorRegister( Program, Features ) );
		Source += NEngineShaderSources::Material_GlassTransmission;
	}
	if ( Program.Domain == EMaterialDomain::PostProcess )
	{
		Source += DepthHelper;
	}

	if ( Program.bCustomHlsl )
	{
		Source += "\n// ---- the material's own HLSL ----\n";
		Source += CustomBody;
		return Source;
	}

	if ( ModelLighting )
	{
		const bool bUnlit = Program.Shading == EMaterialShading::Unlit; // 発光だけの材質は照明を省く。
		if ( bUnlit )
		{
			Source += "\n#define MODEL_SURFACE_UNLIT\n";
		}
		if ( ModelLighting->IsEmpty() )
		{
			Source += "\n#define MODEL_SURFACE_GBUFFER\n";
			Source += NEngineShaderSources::Deferred_GBufferWrite;
		}
		else
		{
			Source += *ModelLighting;
		}
		Source += "\n";
		Source += NEngineShaderSources::Material_ModelSurface;
		Source += "\nModelSurfaceValues EvaluateModelSurface( VertexOutput i )\n{\n";
		Source += EmitInstructions( Program, nullptr, false );
		Source += "\tModelSurfaceValues m = (ModelSurfaceValues)0;\n";
		const auto Output = [&]( const char* Pin ) { return Name( Program.FindOutput( Pin )->Value ); };
		Source += "\tm.Emission = MAT_COLOR( " + Output( "Emissive" ) + " );\n";
		Source += "\tm.Opacity = " + Output( "Opacity" ) + ";\n";
		if ( !bUnlit )
		{
			Source += "\tm.BaseColor = MAT_COLOR( " + Output( "BaseColor" ) + " );\n";
			Source += "\tm.Normal = " + Output( "Normal" ) + ";\n";
			Source += "\tm.Roughness = " + Output( "Roughness" ) + ";\n";
			Source += "\tm.Metallic = " + Output( "Metallic" ) + ";\n";
			Source += "\tm.Specular = " + Output( "Specular" ) + ";\n";
		}
		return Source + "\treturn m;\n}\n";
	}

	// 本文: 命令を、1 つずつ、変数にする
	if ( bShadowDepth )
	{
		Source += "\nfloat EvaluateShadowOpacity( VertexOutput i )\n{\n";
	}
	else if ( bMasked )
	{
		Source += "\nfloat4 EvaluateMaskedSurface( VertexOutput i )\n{\n";
	}
	else
	{
		Source += bSurface ? "\nfloat4 MatEvaluatePixel( VertexOutput i )\n{\n" : "\nfloat4 MatEvaluatePixel( PixelInput i )\n{\n";
	}
	if ( bSurface && Program.bUsesOpaqueDepth && !Program.bCustomHlsl && !bShadowDepth )
	{
		Source += "\tMatSelectLayer( i.Position, i.World );\n";
	}
	Source += EmitInstructions( Program, nullptr, false );
	if ( bSurface && Program.bUsesGlassTransmission && !bShadowDepth )
	{
		// 透過の計算で反射面を選別した後は、色を変えずに深度だけを更新する。
		const auto* Opacity = Program.FindOutput( "Opacity" ); // 面自体が透明なら奥の距離を維持する。
		Source += "\tif ( g_ReflectionOrigin.w > 0.5 )\n\t{\n\t\treturn MatGlassDepthOutput( " + ( Opacity ? Name( Opacity->Value ) : FString( "1.0" ) ) + " );\n\t}\n";
	}

	if ( bShadowDepth )
	{
		const FMaterialOutputValue* Opacity = Program.FindOutput( "Opacity" ); // 色と同じグラフ出力を読む。
		Source += "\treturn " + ( Opacity ? Name( Opacity->Value ) : FString( "1.0" ) ) + ";\n";
	}
	else if ( bSurface )
	{
		Source += SurfaceShading( Program );
	}
	else
	{
		auto Out = [&]( const char* Pin ) -> FString
		{
			const FMaterialOutputValue* Output = Program.FindOutput( Pin );
			return Output != nullptr ? Name( Output->Value ) : FString( "1.0" );
		};
		if ( Program.Domain == EMaterialDomain::PostProcess )
		{
			Source += "\treturn float4( " + Out( "Color" ) + ", 1.0 );\n";
		}
		else if ( Program.Domain == EMaterialDomain::Particle )
		{
			// Particle: 粒子の色（と、不透明度）を掛ける。色は MAT_COLOR を通す（標準見た目の 3D の区間の版では、線形の光で掛ける）
			Source += "\treturn float4( MAT_COLOR( " + Out( "Color" ) + " ) * MAT_COLOR( i.Color.rgb ), " + Out( "Opacity" ) + " * i.Color.a );\n";
		}
		else
		{
			// UI: 部品の色（と、不透明度）を掛ける
			Source += "\treturn float4( " + Out( "Color" ) + ", " + Out( "Opacity" ) + " ) * i.Color;\n";
		}
	}
	Source += "}\n";
	// 書く色は MatSceneOutput を通す（標準見た目の 3D の区間の版では、線形の光で書く）
	if ( bShadowDepth )
	{
		Source += NEngineShaderSources::Material_SurfaceDepthPixel;
	}
	else if ( bMasked )
	{
		Source += "\nfloat4 main( VertexOutput i ) : SV_Target { return MatSceneOutput( MatMaskedOutput( EvaluateMaskedSurface( i ), " + Literal( Program.OpacityCutoff ) + " ) ); }\n";
	}
	else
	{
		Source += bSurface ? "\nfloat4 main( VertexOutput i ) : SV_Target { return MatSceneOutput( MatEvaluatePixel( i ) ); }\n" : "\nfloat4 main( PixelInput i ) : SV_Target { return MatSceneOutput( MatEvaluatePixel( i ) ); }\n";
	}
	return Source;
}

FString NMaterialHlsl::Generate( const FMaterialProgram& Program, const FString& CustomBody, const FMaterialHlslFeatures& Features )
{
	return GeneratePixel( Program, CustomBody, Features, false );
}

FString NMaterialHlsl::GenerateModelSurface( const FMaterialProgram& Program, const FString& ForwardLighting )
{
	if ( !Program.bValid || Program.Domain != EMaterialDomain::Surface || Program.bCustomHlsl || Program.bUsesOpaqueDepth || Program.bUsesGlassTransmission || Program.Shading == EMaterialShading::Substrate )
	{
		return {};
	}
	return GeneratePixel( Program, {}, {}, false, &ForwardLighting );
}

FString NMaterialHlsl::GetMaskedSurfaceDepthPixelSource( const FMaterialProgram& Program )
{
	if ( !Program.bValid || Program.Domain != EMaterialDomain::Surface || Program.bCustomHlsl || Program.OpacityCutoff < 0.0f )
	{
		return FString();
	}
	return GeneratePixel( Program, FString(), FMaterialHlslFeatures(), true );
}

FString NMaterialHlsl::GetSurfaceVertexSource( const FMaterialProgram& Program )
{
	if ( !UsesWorldPositionOffset( Program ) )
	{
		return GetSurfaceVertexSource();
	}
	const FMaterialOutputValue* Offset = Program.FindOutput( "WorldPositionOffset" );
	TArray<bool> Needed;
	NMaterialVertexStage::MarkDependencies( Program, Offset->Value, Needed );
	FString Source = "// Generated by the material system. Surface vertex shader with a WorldPositionOffset\n";
	// パラメーターは、画素シェーダーと同じ置き場（b6）。頂点シェーダーにも置く（CMaterial::BeginSurface）
	Source += FString::Printf( "cbuffer cbMaterialParams : register( b6 )\n{\n\tfloat4 g_Params[%d];\n};\n", Program.Params.Num() > 0 ? Program.Params.Num() : 1 );
	Source += "#define MATERIAL_WORLD_POSITION_OFFSET\n";
	Source += "#define MAT_VERTEX_NORMAL_STEP " + Literal( NMaterialVertexStage::NormalStep ) + "\n";
	Source += SurfaceDeclarations;
	Source += Helpers;
	Source += "\nfloat3 MatWorldPositionOffset( VertexOutput i )\n{\n";
	Source += EmitInstructions( Program, &Needed, true );
	Source += "\treturn " + Name( Offset->Value ) + ";\n}\n";
	Source += NEngineShaderSources::Material_SurfaceVertex;
	return Source;
}
