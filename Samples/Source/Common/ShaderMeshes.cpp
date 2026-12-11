#include "ShaderMeshes.h"

#include "Library/Math/Math.h"

namespace
{
	// 指定された分割数で外向きの法線を持つ球を作る。
	NShaderMeshes::FMesh MakeSphere( int32 SphereSegments, int32 SphereRings )
	{
		NShaderMeshes::FMesh Mesh;
		for ( int32 Ring = 0; Ring <= SphereRings; ++Ring )
		{
			const float32 Theta = NMath::PI * static_cast<float32>( Ring ) / static_cast<float32>( SphereRings );
			for ( int32 Segment = 0; Segment <= SphereSegments; ++Segment )
			{
				const float32 Phi = 2.0f * NMath::PI * static_cast<float32>( Segment ) / static_cast<float32>( SphereSegments );
				const FVector3 Point( NMath::Sin( Theta ) * NMath::Cos( Phi ), NMath::Cos( Theta ), NMath::Sin( Theta ) * NMath::Sin( Phi ) );
				Mesh.Vertices.Add( FShaderVertex3D::Make( Point, Point, FColor32( 255, 255, 255, 255 ), static_cast<float32>( Segment ) / static_cast<float32>( SphereSegments ), static_cast<float32>( Ring ) / static_cast<float32>( SphereRings ) ) );
			}
		}
		const int32 Stride = SphereSegments + 1;
		for ( int32 Ring = 0; Ring < SphereRings; ++Ring )
		{
			for ( int32 Segment = 0; Segment < SphereSegments; ++Segment )
			{
				const uint16 TopLeft = static_cast<uint16>( Ring * Stride + Segment );
				const uint16 TopRight = static_cast<uint16>( TopLeft + 1 );
				const uint16 BottomLeft = static_cast<uint16>( TopLeft + Stride );
				const uint16 BottomRight = static_cast<uint16>( BottomLeft + 1 );
				Mesh.Indices.Add( TopLeft );
				Mesh.Indices.Add( BottomLeft );
				Mesh.Indices.Add( TopRight );
				Mesh.Indices.Add( TopRight );
				Mesh.Indices.Add( BottomLeft );
				Mesh.Indices.Add( BottomRight );
			}
		}
		return Mesh;
	}

	NShaderMeshes::FMesh MakeCube()
	{
		NShaderMeshes::FMesh Mesh;
		// 面の向き（法線）と、面の中の 2 つの軸
		const FVector3 Normals[6] = { FVector3( 1, 0, 0 ), FVector3( -1, 0, 0 ), FVector3( 0, 1, 0 ), FVector3( 0, -1, 0 ), FVector3( 0, 0, 1 ), FVector3( 0, 0, -1 ) };
		const FVector3 AxesU[6] = { FVector3( 0, 1, 0 ), FVector3( 0, 1, 0 ), FVector3( 1, 0, 0 ), FVector3( 1, 0, 0 ), FVector3( 1, 0, 0 ), FVector3( 1, 0, 0 ) };
		const FVector3 AxesV[6] = { FVector3( 0, 0, 1 ), FVector3( 0, 0, 1 ), FVector3( 0, 0, 1 ), FVector3( 0, 0, 1 ), FVector3( 0, 1, 0 ), FVector3( 0, 1, 0 ) };
		const float32 CornerU[4] = { -0.5f, 0.5f, -0.5f, 0.5f };
		const float32 CornerV[4] = { -0.5f, -0.5f, 0.5f, 0.5f };
		for ( int32 Face = 0; Face < 6; ++Face )
		{
			const uint16 First = static_cast<uint16>( Mesh.Vertices.Num() );
			for ( int32 Corner = 0; Corner < 4; ++Corner )
			{
				const FVector3 Point = Normals[Face] * 0.5f + AxesU[Face] * CornerU[Corner] + AxesV[Face] * CornerV[Corner];
				Mesh.Vertices.Add( FShaderVertex3D::Make( Point, Normals[Face], FColor32( 255, 255, 255, 255 ), CornerU[Corner] + 0.5f, CornerV[Corner] + 0.5f ) );
			}
			Mesh.Indices.Add( First );
			Mesh.Indices.Add( static_cast<uint16>( First + 1 ) );
			Mesh.Indices.Add( static_cast<uint16>( First + 2 ) );
			Mesh.Indices.Add( static_cast<uint16>( First + 2 ) );
			Mesh.Indices.Add( static_cast<uint16>( First + 1 ) );
			Mesh.Indices.Add( static_cast<uint16>( First + 3 ) );
		}
		return Mesh;
	}

	NShaderMeshes::FMesh MakeGround()
	{
		NShaderMeshes::FMesh Mesh;
		const float32 Half = NShaderMeshes::GroundHalfSize;
		const FVector3 Up( 0.0f, 1.0f, 0.0f );
		Mesh.Vertices.Add( FShaderVertex3D::Make( FVector3( -Half, 0.0f, -Half ), Up, FColor32( 255, 255, 255, 255 ), 0.0f, 0.0f ) );
		Mesh.Vertices.Add( FShaderVertex3D::Make( FVector3( Half, 0.0f, -Half ), Up, FColor32( 255, 255, 255, 255 ), 1.0f, 0.0f ) );
		Mesh.Vertices.Add( FShaderVertex3D::Make( FVector3( -Half, 0.0f, Half ), Up, FColor32( 255, 255, 255, 255 ), 0.0f, 1.0f ) );
		Mesh.Vertices.Add( FShaderVertex3D::Make( FVector3( Half, 0.0f, Half ), Up, FColor32( 255, 255, 255, 255 ), 1.0f, 1.0f ) );
		const uint16 Indices[6] = { 0, 1, 2, 2, 1, 3 };
		for ( const uint16 Index : Indices )
		{
			Mesh.Indices.Add( Index );
		}
		return Mesh;
	}
}

const NShaderMeshes::FMesh& NShaderMeshes::GetSphere()
{
	static const FMesh Mesh = MakeSphere( 24, 16 );
	return Mesh;
}

const NShaderMeshes::FMesh& NShaderMeshes::GetDetailedSphere()
{
	static const FMesh Mesh = MakeSphere( 128, 80 ); // 接写でも輪郭が滑らかになる分割数。
	return Mesh;
}

const NShaderMeshes::FMesh& NShaderMeshes::GetCube()
{
	static const FMesh Mesh = MakeCube();
	return Mesh;
}

const NShaderMeshes::FMesh& NShaderMeshes::GetGround()
{
	static const FMesh Mesh = MakeGround();
	return Mesh;
}

NShaderMeshes::FMesh NShaderMeshes::MakeGrid( float32 HalfSize, int32 Cells, const TCallable<float32( float32 X, float32 Z )>& Height )
{
	FMesh Mesh;
	if ( Cells < 1 || ( Cells + 1 ) * ( Cells + 1 ) > 65536 || !( HalfSize > 0.0f ) )
	{
		return Mesh;
	}
	const float32 Step = HalfSize * 2.0f / static_cast<float32>( Cells );
	const float32 Delta = Step * 0.5f; // 法線を求める高さの差の幅
	for ( int32 Row = 0; Row <= Cells; ++Row )
	{
		for ( int32 Column = 0; Column <= Cells; ++Column )
		{
			const float32 X = -HalfSize + Step * static_cast<float32>( Column );
			const float32 Z = -HalfSize + Step * static_cast<float32>( Row );
			float32 Y = 0.0f;
			FVector3 Normal( 0.0f, 1.0f, 0.0f );
			if ( Height )
			{
				Y = Height( X, Z );
				const float32 DX = Height( X + Delta, Z ) - Height( X - Delta, Z );
				const float32 DZ = Height( X, Z + Delta ) - Height( X, Z - Delta );
				Normal = FVector3( -DX / ( 2.0f * Delta ), 1.0f, -DZ / ( 2.0f * Delta ) ).Normalized();
			}
			Mesh.Vertices.Add( FShaderVertex3D::Make( FVector3( X, Y, Z ), Normal, FColor32( 255, 255, 255, 255 ), static_cast<float32>( Column ) / static_cast<float32>( Cells ), static_cast<float32>( Row ) / static_cast<float32>( Cells ) ) );
		}
	}
	const int32 Stride = Cells + 1;
	for ( int32 Row = 0; Row < Cells; ++Row )
	{
		for ( int32 Column = 0; Column < Cells; ++Column )
		{
			const uint16 TopLeft = static_cast<uint16>( Row * Stride + Column );
			const uint16 TopRight = static_cast<uint16>( TopLeft + 1 );
			const uint16 BottomLeft = static_cast<uint16>( TopLeft + Stride );
			const uint16 BottomRight = static_cast<uint16>( BottomLeft + 1 );
			Mesh.Indices.Add( TopLeft );
			Mesh.Indices.Add( BottomLeft );
			Mesh.Indices.Add( TopRight );
			Mesh.Indices.Add( TopRight );
			Mesh.Indices.Add( BottomLeft );
			Mesh.Indices.Add( BottomRight );
		}
	}
	return Mesh;
}
