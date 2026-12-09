// SPDX-License-Identifier: MIT
#include "GeometryShapeBatch.h"
#include "Library/Core/Log/Assert.h"
#include "Library/Core/Memory/Memory.h"
#include "Library/Platform/System/BackendSupport.h"

namespace
{
	// 1 回にまとめる頂点の上限。転送領域の 1 ページ（1 MiB）に、頂点（48 バイト）と定数が収まる大きさにする（それより大きいと、描くたびに特別なページが要る）。
	constexpr int32 MaxBatchVertices = 16384;
}

CGeometryShapeBatch::CGeometryShapeBatch( CGeometryVertexSubmitter& InSubmitter, CGeometryOcclusionCulling& InOcclusion )
	: Occlusion( InOcclusion )
	, Submitter( InSubmitter )
{
}

CGeometryShapeBatch::~CGeometryShapeBatch()
{
	DEBUG_CHECK( Pending.IsEmpty() ); // 命令の列の終わりで、Flush を呼び忘れていない。
}

void CGeometryShapeBatch::SetEnabled( bool bInEnabled )
{
	Flush();
	bEnabled = bInEnabled;
}

bool CGeometryShapeBatch::CanBatch( const FDrawCommandView& View )
{
	return ( View.Type == EDrawCommand::Cube3D || View.Type == EDrawCommand::Sphere3D || View.Type == EDrawCommand::Capsule3D || View.Type == EDrawCommand::Cone3D ) && View.Has( FDrawFlag::Fill );
}

bool CGeometryShapeBatch::Add( const TArray<FDrawVertex3D>& Vertices, FDrawRgb Bright, int32 Alpha, bool bAlphaBlend )
{
	if ( !bEnabled )
	{
		return false;
	}
	const int32 Count = Vertices.Num();
	if ( Count <= 0 || Count % 3 != 0 || Count > MaxBatchVertices )
	{
		Flush(); // 直接描く図形の前に、これまでにまとめたものを描く（描く順序を保つ）。
		return false;
	}
	const bool bSameState = Pending.IsEmpty() || ( Bright.R == PendingBright.R && Bright.G == PendingBright.G && Bright.B == PendingBright.B && Alpha == PendingAlpha && bAlphaBlend == bPendingAlphaBlend );
	if ( !bSameState || Pending.Num() + Count > MaxBatchVertices )
	{
		Flush();
	}
	if ( Pending.IsEmpty() )
	{
		Pending.Reserve( MaxBatchVertices ); // 最初の 1 回だけ確保する（Reset は領域を残す）。
		PendingBright = Bright;
		PendingAlpha = Alpha;
		bPendingAlphaBlend = bAlphaBlend;
	}
	FShapeRange Range;
	Range.First = Pending.Num();
	Range.Count = Count;
	Ranges.Add( Range );
	Pending.AddUninitialized( Count );
	FMemory::Memcpy( Pending.GetData() + Range.First, Vertices.GetData(), sizeof( FDrawVertex3D ) * static_cast<usize>( Count ) );
	return true;
}

void CGeometryShapeBatch::Flush()
{
	if ( Pending.IsEmpty() )
	{
		return;
	}
	bool bRecordedDepth = false; // 全体を同期で記録できた場合だけ、後続の図形から遮蔽物として使える。
	const bool bSubmitted = Submitter.Submit( Pending, EGeometryTopology::Triangles, PendingBright, PendingAlpha, bPendingAlphaBlend, -1, true, true, &bRecordedDepth ); // まとめた命令の結果。
	if ( bRecordedDepth && Occlusion.CanAddOccluder() )
	{
		for ( const FShapeRange& Range : Ranges )
		{
			Occlusion.AddSolidOccluder( Pending.GetData() + Range.First, Range.Count, PendingAlpha );
		}
	}
	if ( !bSubmitted )
	{
		// まとめては出せなかった。図形ごとに出し直し、描けなかった図形だけを、報告する（まとめなかったときと、同じ結果にする）。
		bool bAnyRejected = false;
		for ( const FShapeRange& Range : Ranges )
		{
			TArray<FDrawVertex3D> Shape; // 図形 1 つ。
			Shape.AddUninitialized( Range.Count );
			FMemory::Memcpy( Shape.GetData(), Pending.GetData() + Range.First, sizeof( FDrawVertex3D ) * static_cast<usize>( Range.Count ) );
			const bool bShapeSubmitted = Submitter.Submit( Shape, EGeometryTopology::Triangles, PendingBright, PendingAlpha, bPendingAlphaBlend, -1, true, true, &bRecordedDepth ); // 個別の記録結果。
			bAnyRejected = !bShapeSubmitted || bAnyRejected;
			if ( bRecordedDepth )
			{
				Occlusion.AddSolidOccluder( Shape.GetData(), Shape.Num(), PendingAlpha );
			}
		}
		if ( bAnyRejected )
		{
			NBackendSupport::ReportUnsupported( "DrawCommands", "A solid shape was rejected (unsupported input or a failed draw) and skipped" );
		}
	}
	Pending.Reset();
	Ranges.Reset();
}
