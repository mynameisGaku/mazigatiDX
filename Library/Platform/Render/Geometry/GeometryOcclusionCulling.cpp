// SPDX-License-Identifier: MIT
#include "GeometryOcclusionCulling.h"
#include "Library/Core/Log/Assert.h"
#include "Library/Core/Memory/Memory.h"
#include "Library/Math/MathUtils.h"

// 変換の誤差の見積もり（GPU が同じ点から計算するクリップ座標と、ここで倍精度で計算する値の差の上限）:
// GPU の計算は、どの経路も float で (W V) P の行列の積を作り、画面のずれ S を足してから、点 p を掛ける（GPU の経路は行列に S を畳み込み、CPU の経路は点を変換してから S を足す）。
// ここでは、float の Run.ViewProjection（V P に S を畳み込んだもの）に W を倍精度で掛ける。
// どちらも、正確な p W V P S からのずれは、成分ごとに (|p| |W| |V| |P| |S|) の、丸めの単位 u の数倍（GPU が約 14 u、こちらが約 6 u）に収まる（4 項の内積の丸めは 4 u。積と足し算の段ごとに重ねた値）。
// その合計に余裕を持たせて 32 u とする。|V| |P| |S| は、Run.ViewProjectionMagnitude。
namespace
{
	constexpr float64 TransformErrorFactor = 32.0 / 16777216.0; // 変換の誤差の、|p| |W| |V| |P| |S| に対する割合（32 u）。
	constexpr float64 AbsoluteClipError = 1.0e-30; // GPU が、とても小さい値（非正規化数）を 0 にする分の誤差（成分ごと）。
	constexpr float64 BoxPadding = 1.0e-5; // 隠れるかを調べる箱を、角の座標の大きさのこの割合だけ広げる（頂点を作るときの丸めで、頂点が箱をわずかに出うるため）。
	constexpr float64 ExpandPixels = 1.0; // 隠れるかを調べる範囲を、箱の影の外へ広げる量（画素）。線は、線から 0.7 画素ほど離れた画素の中心も塗る。
	constexpr int32 MaxOccluderTriangles = 1024; // 1 つの描画で覚える三角形の上限（超える描画は、覚えない）。
	constexpr int32 MaxRecordedTriangles = 4096; // 前に忘れてから覚える三角形の上限（覚える手間を、フレームごとにおさえる）。
	constexpr float64 MinOccluderArea = 1024.0; // 覚える描画の、画面での広さの下限（画素の数）。小さい面は、ほかの物をほとんど隠さない。
	constexpr float64 MinAreaPerTriangle = 64.0; // 覚える描画の、三角形 1 つあたりの画面での広さの下限（画素の数）。細かい形は、手間に見合わない。

	// 状態が、深度を上げうる書き方か（比べずに書く・Less・LessEqual・Equal・Never 以外の比較で書く）。
	bool MayRaiseDepth( const FGeometryDrawState& State )
	{
		if ( !State.bWriteDepth )
		{
			return false;
		}
		if ( !State.bTestDepth )
		{
			return true; // 比べずに書く経路がある（DX12 の CPU の経路は、比べずに通して書く）。
		}
		return !( State.Compare == EGeometryCompare::Never || State.Compare == EGeometryCompare::Less || State.Compare == EGeometryCompare::Equal || State.Compare == EGeometryCompare::LessEqual );
	}

	// 状態が、描いた面を覚えてよい書き方か: 深度を比べて（Less・LessEqual）書き、偏りが 0 以下（書く深度は、面の深度以下）。
	// このとき、描いたあとの深度は、面が塗った画素で、面の深度以下になる（比べに通れば面の深度、通らなければ、それより小さい値のまま）。
	bool CanOccludeWith( const FGeometryDrawState& State )
	{
		return State.bTestDepth && State.bWriteDepth && ( State.Compare == EGeometryCompare::Less || State.Compare == EGeometryCompare::LessEqual ) && State.DepthBias <= 0 && !State.Mask.IsActive();
	}

	// 状態が、覚えた面より奥の画素を描かない比べ方か（Less・LessEqual・Equal で、偏りが 0 以上。偏りは、深度を奥へずらすだけ）。
	bool CanBeHiddenWith( const FGeometryDrawState& State )
	{
		return State.bTestDepth && ( State.Compare == EGeometryCompare::Less || State.Compare == EGeometryCompare::LessEqual || State.Compare == EGeometryCompare::Equal ) && State.DepthBias >= 0;
	}
}

CGeometryOcclusionCulling::CGeometryOcclusionCulling( FGeometryExecution& InRun )
	: Run( InRun )
	, ViewCulling( InRun )
{
}

void CGeometryOcclusionCulling::BeginTracked() const
{
	if ( Run.OcclusionTrackingDepth++ > 0 || Run.Occlusion == nullptr )
	{
		return;
	}
	// 使わないとき（切ってある・影の絵を描いている・描画先が無い・深度のバージョンを知らない）は、大きさ 0 で合わせる（升目を広げず、覚えた面は忘れる）。
	const bool bUsable = Run.bOcclusionCulling && !Run.bShadowCasting && Run.Geometry != nullptr;
	const uint64 Version = bUsable ? Run.Geometry->GetDepthVersion() : 0;
	const bool bKnown = Version != 0;
	Run.Occlusion->Prepare( Run.Geometry, Version, bKnown ? Run.Geometry->GetWidth() : 0, bKnown ? Run.Geometry->GetHeight() : 0 );
}

void CGeometryOcclusionCulling::EndTracked() const
{
	DEBUG_CHECK( Run.OcclusionTrackingDepth > 0 );
	if ( Run.OcclusionTrackingDepth <= 0 )
	{
		return;
	}
	if ( --Run.OcclusionTrackingDepth > 0 || Run.Occlusion == nullptr || Run.Occlusion->GetVersion() == 0 )
	{
		return;
	}
	const uint64 Version = Run.Geometry != nullptr ? Run.Geometry->GetDepthVersion() : 0; // 追跡の間の描画で、進んだバージョン。
	if ( Version != Run.Occlusion->GetVersion() && MayRaiseDepth( Run.State ) )
	{
		Run.Occlusion->Forget(); // 念のため: 描画の前の NoteDraw が、すでに忘れている。
	}
	Run.Occlusion->AdoptVersion( Version );
}

void CGeometryOcclusionCulling::NoteDraw() const
{
	if ( Run.Occlusion != nullptr && MayRaiseDepth( Run.State ) )
	{
		Run.Occlusion->Forget();
	}
}

void CGeometryOcclusionCulling::Forget() const
{
	if ( Run.Occlusion != nullptr )
	{
		Run.Occlusion->Forget();
	}
}

bool CGeometryOcclusionCulling::IsActive() const
{
	return Run.Occlusion != nullptr && Run.bOcclusionCulling && !Run.bShadowCasting && Run.OcclusionTrackingDepth > 0 && Run.Occlusion->GetWidth() > 0;
}

bool CGeometryOcclusionCulling::IsHidden( const FVector3& Min, const FVector3& Max ) const
{
	if ( !IsActive() || Run.Occlusion->IsEmpty() || !CanBeHiddenWith( Run.State ) )
	{
		return false;
	}
	const FOcclusionTransform* Current = PrepareTransform();
	if ( Current == nullptr )
	{
		return false;
	}
	const FVector3 Pad( static_cast<float32>( BoxPadding * ( NMath::Abs( Min.x ) + NMath::Abs( Max.x ) ) ), static_cast<float32>( BoxPadding * ( NMath::Abs( Min.y ) + NMath::Abs( Max.y ) ) ),
		static_cast<float32>( BoxPadding * ( NMath::Abs( Min.z ) + NMath::Abs( Max.z ) ) ) );
	if ( !Run.Occlusion->IsHidden( *Current, Min - Pad, Max + Pad, ExpandPixels ) )
	{
		return false;
	}
	++Run.NumOccludedDraws;
	return true;
}

bool CGeometryOcclusionCulling::CanAddOccluder() const
{
	return IsActive() && CanOccludeWith( Run.State ) && Run.Occlusion->GetNumRecordedTriangles() < MaxRecordedTriangles;
}

void CGeometryOcclusionCulling::AddSolidOccluder( const FDrawVertex3D* Vertices, int32 NumVertices, int32 Alpha ) const
{
	if ( !Vertices || NumVertices <= 0 || NumVertices / 3 > MaxOccluderTriangles || !CanAddOccluder() )
	{
		return;
	}
	FVector3 Min( Vertices[0].Position[0], Vertices[0].Position[1], Vertices[0].Position[2] ); // 頂点全体の箱の最小点。
	FVector3 Max = Min; // 頂点全体の箱の最大点。
	for ( int32 Index = 1; Index < NumVertices; ++Index )
	{
		const float32* Position = Vertices[Index].Position; // 箱を広げるローカル頂点。
		const FVector3 Point( Position[0], Position[1], Position[2] ); // 箱と比較する点。
		Min = FVector3::Min( Min, Point );
		Max = FVector3::Max( Max, Point );
	}
	AddOccluder( Vertices, NumVertices, nullptr, 0, Alpha, Run.State.Culling, Min, Max );
}

void CGeometryOcclusionCulling::AddOccluder( const FDrawVertex3D* Vertices, int32 NumVertices, const uint32* Indices, int32 NumIndices, int32 Alpha, EGeometryCulling Culling, const FVector3& Min, const FVector3& Max ) const
{
	if ( Vertices == nullptr || !CanAddOccluder() )
	{
		return;
	}
	const int32 NumTriangles = ( Indices != nullptr ? NumIndices : NumVertices ) / 3;
	if ( NumTriangles <= 0 || NumTriangles > MaxOccluderTriangles || Run.Occlusion->GetNumRecordedTriangles() + NumTriangles > MaxRecordedTriangles )
	{
		return;
	}
	const FOcclusionTransform* Current = PrepareTransform();
	if ( Current == nullptr )
	{
		return;
	}
	const float64 Area = Run.Occlusion->GetScreenArea( *Current, Min, Max );
	if ( !( Area >= MinOccluderArea ) || !( Area >= MinAreaPerTriangle * static_cast<float64>( NumTriangles ) ) )
	{
		return;
	}
	Run.Occlusion->AddTriangles( *Current, Vertices, NumVertices, Indices, NumIndices, Alpha, Culling );
}

const FOcclusionTransform* CGeometryOcclusionCulling::PrepareTransform() const
{
	if ( !ViewCulling.PrepareViewProjection() )
	{
		return nullptr;
	}
	if ( TransformSerial == Run.ViewProjectionSerial && FMemory::Memcmp( &TransformWorld, &Run.World, sizeof( FMatrix4x4 ) ) == 0 )
	{
		return &Transform; // ワールドもカメラも替わっていない。
	}
	for ( int32 Row = 0; Row < 4; ++Row )
	{
		for ( int32 Column = 0; Column < 4; ++Column )
		{
			float64 Value = 0.0;
			float64 Magnitude = 0.0;
			for ( int32 Inner = 0; Inner < 4; ++Inner )
			{
				const float64 WorldValue = static_cast<float64>( Run.World.m[Row][Inner] );
				Value += WorldValue * static_cast<float64>( Run.ViewProjection.m[Inner][Column] );
				Magnitude += NMath::Abs( WorldValue ) * Run.ViewProjectionMagnitude[Inner][Column];
			}
			Transform.Clip[Row][Column] = Value;
			Transform.Error[Row][Column] = TransformErrorFactor * Magnitude + ( Row == 3 ? AbsoluteClipError : 0.0 );
		}
	}
	TransformWorld = Run.World;
	TransformSerial = Run.ViewProjectionSerial;
	return &Transform;
}

FScopedOcclusionTracking::FScopedOcclusionTracking( const CGeometryOcclusionCulling& InOcclusion )
	: Occlusion( InOcclusion )
{
	Occlusion.BeginTracked();
}

FScopedOcclusionTracking::~FScopedOcclusionTracking()
{
	Occlusion.EndTracked();
}
