// SPDX-License-Identifier: MIT
#include "MaterialLink.h"

#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Common/EditorCulture.h"

namespace
{
	class FTypeResolver
	{
	public:
		explicit FTypeResolver( const FMaterialGraph& InGraph )
			: Graph( InGraph )
		{
		}

		EMaterialValueType Resolve( int32 NodeId )
		{
			if ( const EMaterialValueType* Known = Types.Find( NodeId ) )
			{
				return *Known;
			}
			const FMaterialNode* Node = Graph.FindNode( NodeId );
			if ( Node == nullptr )
			{
				return EMaterialValueType::Float;
			}
			Types.Add( NodeId, EMaterialValueType::Float ); // 輪になったグラフでも止まるように、先に仮の型を入れる。
			const EMaterialValueType Type = ResolveKind( *Node );
			Types.Add( NodeId, Type );
			return Type;
		}

		TMap<int32, EMaterialValueType> Types;

	private:
		bool IsLinked( const FMaterialNode& Node, int32 Pin ) const
		{
			return Pin < Node.Inputs.Num() && Node.Inputs[Pin] >= 0;
		}

		// 計算のピンに届く型。つないでいなければ数。層は計算に使えないので、コンパイラーは数の 0 に置き換える
		EMaterialValueType ResolvePin( const FMaterialNode& Node, int32 Pin )
		{
			const EMaterialValueType Type = IsLinked( Node, Pin ) ? Resolve( Node.Inputs[Pin] ) : EMaterialValueType::Float;
			return Type == EMaterialValueType::Slab ? EMaterialValueType::Float : Type;
		}

		// 数（Float）は、相手のベクトルの成分の数に広がる。成分の数が違うベクトルどうしは誤りで、コンパイラーは Float の 0 に置き換える
		EMaterialValueType Combine( EMaterialValueType A, EMaterialValueType B ) const
		{
			const int32 NumA = NMaterial::NumComponents( A );
			const int32 NumB = NMaterial::NumComponents( B );
			if ( NumA != NumB && NumA != 1 && NumB != 1 )
			{
				return EMaterialValueType::Float;
			}
			return NumA == 1 ? B : A;
		}

		EMaterialValueType ResolveKind( const FMaterialNode& Node )
		{
			using K = EMaterialNodeKind;
			switch ( Node.Kind )
			{
			case K::Constant:
			case K::VectorParameter:
			case K::ParameterCollectionVector:
				return NMaterial::TypeFromComponents( NMath::Clamp( Node.ValueComponents, 1, 4 ) );

			case K::TexCoord:
			case K::Size:
			case K::Panner:
			case K::Tiling:
				return EMaterialValueType::Float2;

			case K::WorldPosition:
			case K::LocalPosition:
			case K::LocalNormal:
			case K::LocalNormalToWorld:
			case K::WorldNormal:
			case K::CameraVector:
			case K::WorldTangent:
			case K::WorldBitangent:
			case K::GlassTransmission:
			case K::Noise3DNormal:
			case K::TravelingWaves:
			case K::NormalMap:
				return EMaterialValueType::Float3;

			case K::TextureSample:
			case K::TextureSampleTiled:
			case K::VertexColor:
			case K::SceneColor:
				return EMaterialValueType::Float4;

			case K::Add:
			case K::Subtract:
			case K::Multiply:
			case K::Divide:
			case K::Min:
			case K::Max:
			case K::Power:
			case K::Mod:
			case K::Step:
				return Combine( ResolvePin( Node, 0 ), ResolvePin( Node, 1 ) );

			case K::Lerp:
			{
				const EMaterialValueType Type = Combine( ResolvePin( Node, 0 ), ResolvePin( Node, 1 ) );
				const int32 NumAlpha = NMaterial::NumComponents( ResolvePin( Node, 2 ) );
				return NumAlpha == 1 || NumAlpha == NMaterial::NumComponents( Type ) ? Type : EMaterialValueType::Float;
			}
			case K::Clamp:
				return ResolvePin( Node, 0 );
			case K::SmoothStep:
				return ResolvePin( Node, 2 );

			case K::Abs:
			case K::Saturate:
			case K::OneMinus:
			case K::Negate:
			case K::Sin:
			case K::Cos:
			case K::Frac:
			case K::Floor:
			case K::Ceil:
			case K::Sqrt:
			case K::Normalize:
				return ResolvePin( Node, 0 );

			case K::Append:
			{
				int32 Total = 0;
				for ( int32 Pin = 0; Pin < 4; ++Pin )
				{
					if ( Pin < 2 || IsLinked( Node, Pin ) )
					{
						Total += NMaterial::NumComponents( ResolvePin( Node, Pin ) );
					}
				}
				return NMaterial::TypeFromComponents( NMath::Min( Total, 4 ) );
			}
			case K::Mask:
				return ResolveMask( Node );

			case K::SubstrateSlab:
			case K::SubstrateMix:
			case K::SubstrateLayer:
				return EMaterialValueType::Slab;

			default:
				return EMaterialValueType::Float; // 数を 1 つだけ出すノード。
			}
		}

		EMaterialValueType ResolveMask( const FMaterialNode& Node )
		{
			const int32 NumInput = NMaterial::NumComponents( ResolvePin( Node, 0 ) );
			const int32 NumLetters = Node.Name.Len();
			if ( NumLetters < 1 || NumLetters > 4 )
			{
				return EMaterialValueType::Float;
			}
			for ( int32 Index = 0; Index < NumLetters; ++Index )
			{
				const char Letter = Node.Name[Index];
				int32 Component = -1;
				for ( int32 Candidate = 0; Candidate < 4 && Component < 0; ++Candidate )
				{
					if ( Letter == "xyzw"[Candidate] || Letter == "rgba"[Candidate] )
					{
						Component = Candidate;
					}
				}
				if ( Component < 0 || Component >= NumInput )
				{
					return EMaterialValueType::Float;
				}
			}
			return NMaterial::TypeFromComponents( NumLetters );
		}

		const FMaterialGraph& Graph;
	};

	const char* GetSizeRefusal( EMaterialValueType Source, int32 NumNeeded )
	{
		const int32 NumSource = NMaterial::NumComponents( Source );
		if ( Source == EMaterialValueType::Slab )
		{
			return NEditorCulture::Text( "層（Slab）は、層を受けるピンにだけつなげます。", "A slab can only be linked to a slab pin." );
		}
		if ( NumSource > 1 && NumSource < NumNeeded )
		{
			return NEditorCulture::Text( "成分が足りません。Append で成分を足してください。", "Not enough components. Add some with Append." );
		}
		return nullptr;
	}

	const char* GetSlabRefusal( EMaterialValueType Source )
	{
		return Source == EMaterialValueType::Slab ? nullptr : NEditorCulture::Text( "このピンには、SubstrateSlab などの層（Slab）をつなぎます。", "This pin needs a slab, such as SubstrateSlab." );
	}
}

TMap<int32, EMaterialValueType> NMaterialLink::ResolveTypes( const FMaterialGraph& Graph )
{
	FTypeResolver Resolver( Graph );
	for ( const FMaterialNode& Node : Graph.Nodes )
	{
		Resolver.Resolve( Node.Id );
	}
	return Resolver.Types;
}

TArray<int32> NMaterialLink::CollectSources( const FMaterialGraph& Graph, int32 NodeId )
{
	TArray<int32> Sources;
	Sources.Add( NodeId );
	for ( int32 Index = 0; Index < Sources.Num(); ++Index ) // 見つけたノードを後ろへ足しながら、最後までたどる。
	{
		const FMaterialNode* Node = Graph.FindNode( Sources[Index] );
		for ( int32 Pin = 0; Node != nullptr && Pin < Node->Inputs.Num(); ++Pin )
		{
			const int32 Input = Node->Inputs[Pin];
			if ( Input >= 0 && !Sources.Contains( Input ) )
			{
				Sources.Add( Input );
			}
		}
	}
	return Sources;
}

const char* NMaterialLink::GetRefusal( EMaterialValueType Source, EMaterialPinExpect Expect )
{
	switch ( Expect )
	{
	case EMaterialPinExpect::Slab:
		return GetSlabRefusal( Source );
	case EMaterialPinExpect::Float2:
		return GetSizeRefusal( Source, 2 );
	case EMaterialPinExpect::Float3:
		return GetSizeRefusal( Source, 3 );
	default:
		return GetSizeRefusal( Source, 1 );
	}
}

const char* NMaterialLink::GetRefusal( EMaterialValueType Source, EMaterialValueType Output )
{
	return Output == EMaterialValueType::Slab ? GetSlabRefusal( Source ) : GetSizeRefusal( Source, NMaterial::NumComponents( Output ) );
}
