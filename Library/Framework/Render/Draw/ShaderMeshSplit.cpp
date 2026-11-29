// SPDX-License-Identifier: MIT
#include "ShaderMeshSplit.h"

#include "Library/Core/Collection/Array.h"
#include "Library/Framework/Render/Draw/DrawCommand.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Types/ShaderVertex.h"

bool NShaderMeshSplit::FitsOneCommand( int32 NumVertices, int32 NumIndices )
{
	const size_t Words = FDrawPrimitiveShader3DData::GetCommandWords( NumVertices, NumIndices );
	return Words > 0 && Words <= static_cast<size_t>( NDrawCommand::MaxWords );
}

bool NShaderMeshSplit::DrawTriangles( FDrawContext& Draw, const FShaderVertex3D* Vertices, int32 NumVertices, const uint16* Indices, int32 NumIndices, int32* OutNumCommands )
{
	if ( OutNumCommands != nullptr )
	{
		*OutNumCommands = 0;
	}
	if ( Vertices == nullptr || Indices == nullptr || NumVertices <= 0 || NumIndices <= 0 || NumIndices % 3 != 0 )
	{
		return false;
	}
	// 一部だけ描いて形が欠けないよう、先に全部を確かめる
	for ( int32 Index = 0; Index < NumIndices; ++Index )
	{
		if ( Indices[Index] >= NumVertices )
		{
			return false;
		}
	}
	for ( int32 Index = 0; Index < NumVertices; ++Index )
	{
		if ( !Vertices[Index].IsValid() )
		{
			return false;
		}
	}
	if ( FitsOneCommand( NumVertices, NumIndices ) )
	{
		const bool bRecorded = Draw.PrimitiveIndexedShader3D( Vertices, NumVertices, Indices, NumIndices, EDrawPrimitive::Triangles );
		if ( bRecorded && OutNumCommands != nullptr )
		{
			*OutNumCommands = 1;
		}
		return bRecorded;
	}
	TArray<int32> LocalIndex; // 元の頂点の番号 -> 塊の中の番号（-1 は、まだ入れていない）
	LocalIndex.SetNum( NumVertices );
	for ( int32 Index = 0; Index < NumVertices; ++Index )
	{
		LocalIndex[Index] = -1;
	}
	TArray<int32> Used; // 塊に入れた元の頂点（次の塊のために、印を戻す）
	TArray<FShaderVertex3D> ChunkVertices;
	TArray<uint16> ChunkIndices;
	int32 Commands = 0;
	auto Flush = [&]()
	{
		if ( ChunkIndices.IsEmpty() )
		{
			return true;
		}
		if ( !Draw.PrimitiveIndexedShader3D( ChunkVertices.GetData(), ChunkVertices.Num(), ChunkIndices.GetData(), ChunkIndices.Num(), EDrawPrimitive::Triangles ) )
		{
			return false;
		}
		++Commands;
		for ( int32 Vertex : Used )
		{
			LocalIndex[Vertex] = -1;
		}
		Used.Empty();
		ChunkVertices.Empty();
		ChunkIndices.Empty();
		return true;
	};
	for ( int32 First = 0; First < NumIndices; First += 3 )
	{
		// この三角形で、塊に新しく入る頂点の数（同じ頂点が 2 回出る、つぶれた三角形も数え過ぎない）
		int32 NewVertices = 0;
		for ( int32 Corner = 0; Corner < 3; ++Corner )
		{
			const uint16 Vertex = Indices[First + Corner];
			bool bRepeated = false;
			for ( int32 Earlier = 0; Earlier < Corner; ++Earlier )
			{
				bRepeated = bRepeated || Indices[First + Earlier] == Vertex;
			}
			if ( LocalIndex[Vertex] < 0 && !bRepeated )
			{
				++NewVertices;
			}
		}
		if ( !FitsOneCommand( ChunkVertices.Num() + NewVertices, ChunkIndices.Num() + 3 ) && !Flush() )
		{
			return false;
		}
		for ( int32 Corner = 0; Corner < 3; ++Corner )
		{
			const uint16 Vertex = Indices[First + Corner];
			if ( LocalIndex[Vertex] < 0 )
			{
				LocalIndex[Vertex] = ChunkVertices.Num();
				ChunkVertices.Add( Vertices[Vertex] );
				Used.Add( Vertex );
			}
			ChunkIndices.Add( static_cast<uint16>( LocalIndex[Vertex] ) );
		}
	}
	if ( !Flush() )
	{
		return false;
	}
	if ( OutNumCommands != nullptr )
	{
		*OutNumCommands = Commands;
	}
	return true;
}
