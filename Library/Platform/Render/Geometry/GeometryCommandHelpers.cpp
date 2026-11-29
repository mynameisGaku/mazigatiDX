// SPDX-License-Identifier: MIT
#include "GeometryCommandHelpers.h"
#include "Library/Math/MathUtils.h"

bool NGeometryCommand::AreFinite( const float32* Values, int32 Count )
{
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		if ( !NMath::IsFinite( Values[Index] ) )
		{
			return false;
		}
	}
	return true;
}

FMatrix4x4 NGeometryCommand::ToMatrix( const FDrawMatrixData& Data )
{
	FMatrix4x4 Result; // 最終列は(0,0,0,1)。
	for ( int32 Row = 0; Row < 4; ++Row )
	{
		for ( int32 Column = 0; Column < 3; ++Column )
		{
			Result.m[Row][Column] = Data.M[Row * 3 + Column];
		}
	}
	return Result;
}

FDrawVertex3D NGeometryCommand::Vertex( const float32 ( &Position )[3], FDrawRgb Color )
{
	FDrawVertex3D Result; // 法線と画像座標は使わない。
	FMemory::Memcpy( Result.Position, Position, sizeof( Position ) );
	Result.Diffuse[0] = Color.R;
	Result.Diffuse[1] = Color.G;
	Result.Diffuse[2] = Color.B;
	return Result;
}

void NGeometryCommand::SetSpecular( TArray<FDrawVertex3D>& Vertices, FDrawRgb Specular )
{
	for ( FDrawVertex3D& Value : Vertices )
	{
		Value.Specular[0] = Specular.R;
		Value.Specular[1] = Specular.G;
		Value.Specular[2] = Specular.B;
	}
}

FColor NGeometryCommand::ToColor( const float32 ( &Values )[3] )
{
	return FColor( Values[0], Values[1], Values[2], 1.0f );
}

float32 NGeometryCommand::GetFogFactor( const FDrawFogData& Fog, float32 Depth )
{
	constexpr float32 MaxExponent = 80.0f; // カメラの後ろの遠い点で、Exp が無限大にならないように（float の範囲は約 88）。
	float32 Factor = 1.0f; // 通常の（フォグなしの）見え方。
	switch ( static_cast<EDrawFogMode>( Fog.Mode ) )
	{
	case EDrawFogMode::Exponential:
		Factor = NMath::Exp( NMath::Min( -Fog.Density * Depth, MaxExponent ) );
		break;
	case EDrawFogMode::ExponentialSquared:
		Factor = NMath::Exp( -( Fog.Density * Depth ) * ( Fog.Density * Depth ) );
		break;
	case EDrawFogMode::Linear:
		Factor = Fog.End > Fog.Start ? ( Fog.End - Depth ) / ( Fog.End - Fog.Start ) : ( Depth < Fog.End ? 1.0f : 0.0f );
		break;
	default:
		break;
	}
	return NMath::IsFinite( Factor ) ? Factor : 1.0f;
}

float32 NGeometryCommand::GetFogVisibility( const FDrawFogData& Fog, float32 Depth )
{
	return NMath::Clamp( GetFogFactor( Fog, Depth ), 0.0f, 1.0f );
}

float32 NGeometryCommand::GetHeightFogFactor( const FDrawFogData& Fog, float32 Height )
{
	float32 Factor = 1.0f; // 通常の（フォグなしの）見え方。
	const float32 Below = NMath::Max( 0.0f, Fog.Start - Height ); // Start より下の深さ。
	switch ( static_cast<EDrawFogMode>( Fog.Mode ) )
	{
	case EDrawFogMode::Exponential:
		Factor = NMath::Exp( -Fog.Density * Below );
		break;
	case EDrawFogMode::ExponentialSquared:
		Factor = NMath::Exp( -( Fog.Density * Below ) * ( Fog.Density * Below ) );
		break;
	case EDrawFogMode::Linear:
		Factor = 1.0f - ( Fog.End != Fog.Start ? ( Height - Fog.Start ) / ( Fog.End - Fog.Start ) : ( Height < Fog.End ? 1.0f : 0.0f ) );
		break;
	default:
		break;
	}
	return NMath::IsFinite( Factor ) ? Factor : 1.0f;
}

float32 NGeometryCommand::GetHeightFogVisibility( const FDrawFogData& Fog, float32 Height )
{
	return NMath::Clamp( GetHeightFogFactor( Fog, Height ), 0.0f, 1.0f );
}

int32 NGeometryCommand::ToByte( float32 Value )
{
	return NMath::IsFinite( Value ) ? static_cast<int32>( NMath::Clamp( Value, 0.0f, 1.0f ) * 255.0f + 0.5f ) : 0;
}

namespace
{
	// 切る前後の線の端（同次クリップ座標・色・画像座標）。
	struct FLineEnd
	{
		float32 Position[4] = {};
		float32 Color[4] = {};
		float32 U = 0, V = 0;
	};

	FLineEnd MakeLineEnd( const FGeometryVertex& Vertex )
	{
		FLineEnd End;
		for ( int32 Index = 0; Index < 4; ++Index )
		{
			End.Position[Index] = Vertex.Position[Index];
		}
		End.Color[0] = Vertex.Color.r;
		End.Color[1] = Vertex.Color.g;
		End.Color[2] = Vertex.Color.b;
		End.Color[3] = Vertex.Color.a;
		End.U = Vertex.U;
		End.V = Vertex.V;
		return End;
	}

	FLineEnd Mix( const FLineEnd& From, const FLineEnd& To, float32 Alpha )
	{
		FLineEnd End;
		for ( int32 Index = 0; Index < 4; ++Index )
		{
			End.Position[Index] = From.Position[Index] + ( To.Position[Index] - From.Position[Index] ) * Alpha;
			End.Color[Index] = From.Color[Index] + ( To.Color[Index] - From.Color[Index] ) * Alpha;
		}
		End.U = From.U + ( To.U - From.U ) * Alpha;
		End.V = From.V + ( To.V - From.V ) * Alpha;
		return End;
	}

	// 面 Distance >= 0 の側だけを残す。全部が外なら false。
	bool ClipToSide( FLineEnd& First, FLineEnd& Second, float32 DistanceFirst, float32 DistanceSecond )
	{
		if ( DistanceFirst < 0.0f && DistanceSecond < 0.0f )
		{
			return false;
		}
		if ( DistanceFirst < 0.0f )
		{
			First = Mix( First, Second, DistanceFirst / ( DistanceFirst - DistanceSecond ) );
		}
		else if ( DistanceSecond < 0.0f )
		{
			Second = Mix( First, Second, DistanceFirst / ( DistanceFirst - DistanceSecond ) );
		}
		return true;
	}

	FGeometryVertex MakeCorner( const FLineEnd& End, float32 NdcX, float32 NdcY )
	{
		FGeometryVertex Vertex;
		Vertex.Position[0] = NdcX * End.Position[3];
		Vertex.Position[1] = NdcY * End.Position[3];
		Vertex.Position[2] = End.Position[2];
		Vertex.Position[3] = End.Position[3];
		const auto ToChannel = []( float32 Value ) { return static_cast<uint8>( NMath::Clamp( Value + 0.5f, 0.0f, 255.0f ) ); };
		Vertex.Color = FColor32( ToChannel( End.Color[0] ), ToChannel( End.Color[1] ), ToChannel( End.Color[2] ), ToChannel( End.Color[3] ) );
		Vertex.U = End.U;
		Vertex.V = End.V;
		return Vertex;
	}
}

void NGeometryCommand::ExpandLinesToQuads( const FGeometryVertex* Lines, int32 NumVertices, float32 ViewportWidth, float32 ViewportHeight, float32 HalfWidth, TArray<FGeometryVertex>& Out )
{
	constexpr float32 Guard = 2.0f; // 画面の端から、画面の大きさだけ外まで残す（NDC で -2..2）。
	constexpr float32 MinimumW = 1.0e-6f; // これ以下の W は、画面へ移せない。
	constexpr float32 MinimumPixelLength = 1.0e-4f; // 画面での長さが、これ以下の線は、向きが決まらないので描かない。
	if ( Lines == nullptr || NumVertices < 2 || !( ViewportWidth > 0.0f ) || !( ViewportHeight > 0.0f ) || !( HalfWidth > 0.0f ) )
	{
		return;
	}
	Out.Reserve( Out.Num() + NumVertices / 2 * 3 );
	for ( int32 Index = 0; Index + 1 < NumVertices; Index += 2 )
	{
		FLineEnd First = MakeLineEnd( Lines[Index] ), Second = MakeLineEnd( Lines[Index + 1] );
		// 近い面（z >= 0）と、画面の外の面で切る（同次座標のまま。透視でも、線のまま）。
		const bool bKept = ClipToSide( First, Second, First.Position[2], Second.Position[2] )
			&& ClipToSide( First, Second, First.Position[0] + Guard * First.Position[3], Second.Position[0] + Guard * Second.Position[3] )
			&& ClipToSide( First, Second, Guard * First.Position[3] - First.Position[0], Guard * Second.Position[3] - Second.Position[0] )
			&& ClipToSide( First, Second, First.Position[1] + Guard * First.Position[3], Second.Position[1] + Guard * Second.Position[3] )
			&& ClipToSide( First, Second, Guard * First.Position[3] - First.Position[1], Guard * Second.Position[3] - Second.Position[1] );
		if ( !bKept || !( First.Position[3] > MinimumW ) || !( Second.Position[3] > MinimumW ) )
		{
			continue;
		}
		const float32 FirstX = First.Position[0] / First.Position[3], FirstY = First.Position[1] / First.Position[3];
		const float32 SecondX = Second.Position[0] / Second.Position[3], SecondY = Second.Position[1] / Second.Position[3];
		const float32 PixelX = ( SecondX - FirstX ) * 0.5f * ViewportWidth, PixelY = ( SecondY - FirstY ) * 0.5f * ViewportHeight; // 画素での向き。
		const float32 Length = NMath::Sqrt( PixelX * PixelX + PixelY * PixelY );
		if ( !( Length > MinimumPixelLength ) || !NMath::IsFinite( Length ) )
		{
			continue;
		}
		const float32 OffsetX = -PixelY / Length * HalfWidth * 2.0f / ViewportWidth, OffsetY = PixelX / Length * HalfWidth * 2.0f / ViewportHeight; // 向きに垂直に、半分の幅だけ（NDC）。
		const FGeometryVertex FirstPlus = MakeCorner( First, FirstX + OffsetX, FirstY + OffsetY ), FirstMinus = MakeCorner( First, FirstX - OffsetX, FirstY - OffsetY );
		const FGeometryVertex SecondPlus = MakeCorner( Second, SecondX + OffsetX, SecondY + OffsetY ), SecondMinus = MakeCorner( Second, SecondX - OffsetX, SecondY - OffsetY );
		Out.Add( FirstPlus );
		Out.Add( FirstMinus );
		Out.Add( SecondPlus );
		Out.Add( FirstMinus );
		Out.Add( SecondMinus );
		Out.Add( SecondPlus );
	}
}
