// SPDX-License-Identifier: MIT
#include "StaticModelMeshletBuilder.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Math/MathUtils.h"

namespace
{
	// 他の配列も含めて上限に収まるときだけ容量を増やす。詰めれば入る場合は余分な容量を先に手放す。
	template <typename T>
	bool ReserveFor( TArray<T>& Array, int32 Count, FStaticModelMeshletData& Data )
	{
		if ( Count <= Array.Max() )
		{
			return true;
		}
		uint64 Available = Data.Settings.MaxBytes - Data.GetAllocatedBytes(); // 現在まだ容量として確保していない量。
		if ( static_cast<uint64>( Count - Array.Max() ) * sizeof( T ) > Available )
		{
			Data.Meshlets.Shrink();
			Data.VertexReferences.Shrink();
			Available = Data.Settings.MaxBytes - Data.GetAllocatedBytes();
			if ( static_cast<uint64>( Count - Array.Max() ) * sizeof( T ) > Available )
			{
				return false;
			}
		}
		const uint64 Capacity = static_cast<uint64>( Array.Max() ); // 今の要素数と別に、現在確保済みの容量。
		const uint64 Desired = NMath::Max( static_cast<uint64>( Count ), Capacity + Capacity / 2 + 16 ); // 連続追加時の再確保を減らす。
		const uint64 Limit = NMath::Min( Capacity + Available / sizeof( T ), static_cast<uint64>( TNumericLimits<int32>::Max() ) ); // バイト予算と配列の要素数で表せる上限。
		Array.Reserve( static_cast<int32>( NMath::Min( Desired, Limit ) ) );
		return true;
	}

	// 球の中心を丸めた後も元の頂点が収まるよう、最も遠い点までの距離を倍精度で求める。
	bool BuildBounds( const TArray<FMeshVertex>& Vertices, const TArray<uint32>& References, FStaticModelMeshlet& Meshlet )
	{
		const int32 First = static_cast<int32>( Meshlet.FirstVertexReference ); // このまとまりの参照を読む先頭。
		const int32 End = First + static_cast<int32>( Meshlet.NumVertexReferences ); // 次のまとまりの参照の先頭。
		const float32* Initial = Vertices[static_cast<int32>( References[First] )].Position; // 外接箱の初期値に使う頂点。
		float64 Minimum[3] = { Initial[0], Initial[1], Initial[2] }; // 参照する点をすべて含む箱の小さい側。
		float64 Maximum[3] = { Initial[0], Initial[1], Initial[2] }; // 同じ箱の大きい側。
		for ( int32 Index = First; Index < End; ++Index )
		{
			const float32* Position = Vertices[static_cast<int32>( References[Index] )].Position; // 元の不変モデルの座標。
			for ( int32 Axis = 0; Axis < 3; ++Axis )
			{
				if ( !NMath::IsFinite( Position[Axis] ) )
				{
					return false;
				}
				const float64 Value = Position[Axis]; // 大きな座標でも箱の差を安全に求める。
				Minimum[Axis] = NMath::Min( Minimum[Axis], Value );
				Maximum[Axis] = NMath::Max( Maximum[Axis], Value );
			}
		}
		for ( int32 Axis = 0; Axis < 3; ++Axis )
		{
			Meshlet.BoundsCenter[Axis] = static_cast<float32>( 0.5 * ( Minimum[Axis] + Maximum[Axis] ) );
		}
		float64 RadiusSquared = 0.0; // 保存した中心から全頂点を包む距離の二乗。
		for ( int32 Index = First; Index < End; ++Index )
		{
			const float32* Position = Vertices[static_cast<int32>( References[Index] )].Position; // 距離を測る元の座標。
			float64 DistanceSquared = 0.0; // 中心からこの点までの距離の二乗。
			for ( int32 Axis = 0; Axis < 3; ++Axis )
			{
				const float64 Offset = static_cast<float64>( Position[Axis] ) - Meshlet.BoundsCenter[Axis]; // 保存済みの中心との差。
				DistanceSquared += Offset * Offset;
			}
			RadiusSquared = NMath::Max( RadiusSquared, DistanceSquared );
		}
		const float64 Radius = NMath::Sqrt( RadiusSquared ); // float32 に収まる球だけを採用する。
		if ( Radius > TNumericLimits<float32>::Max() )
		{
			return false;
		}
		Meshlet.BoundsRadius = Radius == 0.0 ? 0.0f : NMath::NextAfter( static_cast<float32>( Radius ), TNumericLimits<float32>::Infinity() ); // 最後の丸め誤差を外側へ広げる。
		return NMath::IsFinite( Meshlet.BoundsRadius );
	}

	// 3 成分の向きの長さの二乗。微小な三角形から非常に大きい三角形まで倍精度で求める。
	float64 LengthSquared( const float64 ( &Value )[3] )
	{
		return Value[0] * Value[0] + Value[1] * Value[1] + Value[2] * Value[2];
	}

	// 元の頂点順で単位法線を求め、三角形の面積の 2 倍を返す。頂点が重なるか、ほぼ一直線上なら 0 を返す。
	float64 GetFaceNormal( const FStaticModelSurfaceData& Surface, int32 FirstIndex, float64 ( &Out )[3] )
	{
		const float32* A = Surface.Vertices[static_cast<int32>( Surface.Indices[FirstIndex] )].Position; // 三角形の最初の点。
		const float32* B = Surface.Vertices[static_cast<int32>( Surface.Indices[FirstIndex + 1] )].Position; // 三角形の次の点。
		const float32* C = Surface.Vertices[static_cast<int32>( Surface.Indices[FirstIndex + 2] )].Position; // 三角形の終わりの点。
		const float64 AB[3] = { static_cast<float64>( B[0] ) - A[0], static_cast<float64>( B[1] ) - A[1], static_cast<float64>( B[2] ) - A[2] }; // 最初から 2 点目への辺。
		const float64 AC[3] = { static_cast<float64>( C[0] ) - A[0], static_cast<float64>( C[1] ) - A[1], static_cast<float64>( C[2] ) - A[2] }; // 最初から 3 点目への辺。
		const float64 Normal[3] = { AB[1] * AC[2] - AB[2] * AC[1], AB[2] * AC[0] - AB[0] * AC[2], AB[0] * AC[1] - AB[1] * AC[0] }; // 元の頂点順での外積。
		const float64 Squared = LengthSquared( Normal ); // 面積の 2 倍に相当する外積の長さの二乗。
		constexpr float64 MinSineSquared = 1.0e-16; // 外積の丸め誤差で法線の向きを見誤るほど平行な辺を除く。
		if ( !( Squared > MinSineSquared * LengthSquared( AB ) * LengthSquared( AC ) ) )
		{
			return 0.0;
		}
		const float64 DoubleArea = NMath::Sqrt( Squared ); // 元の座標での三角形の面積の 2 倍。
		const float64 InverseLength = 1.0 / DoubleArea; // 法線の長さを 1 にする係数。
		for ( int32 Axis = 0; Axis < 3; ++Axis )
		{
			Out[Axis] = Normal[Axis] * InverseLength;
		}
		return DoubleArea;
	}

	// 片面材質の法線を共通の半球に収められるときだけ、軸と内積の下限を保存する。
	void BuildNormalCone( const FStaticModelSurfaceData& Surface, FStaticModelMeshlet& Meshlet )
	{
		if ( Meshlet.MaterialIndex < 0 || Surface.Materials[Meshlet.MaterialIndex].bDoubleSided )
		{
			return;
		}
		const int32 First = static_cast<int32>( Meshlet.FirstIndex ); // 法線を求める最初の三角形の位置。
		const int32 End = First + static_cast<int32>( Meshlet.NumIndices ); // このまとまりの三角形の終点。
		float64 MinDoubleArea = TNumericLimits<float32>::Max(); // 保存できる値を上限とし、全三角形の面積の下限を取る。
		float64 Sum[3] = {}; // すべての面法線を等しく足した方向。
		for ( int32 Index = First; Index < End; Index += 3 )
		{
			float64 Normal[3]; // 向きが確定した面の単位法線。
			const float64 DoubleArea = GetFaceNormal( Surface, Index, Normal ); // 小さな面も含めて画面上の面積を見積もる。
			if ( DoubleArea == 0.0 )
			{
				return;
			}
			for ( int32 Axis = 0; Axis < 3; ++Axis )
			{
				Sum[Axis] += Normal[Axis];
			}
			MinDoubleArea = NMath::Min( MinDoubleArea, DoubleArea );
		}
		const float64 Length = NMath::Sqrt( LengthSquared( Sum ) ); // 法線が互いに打ち消し合った場合は軸を選ばない。
		if ( Length < 1.0e-10 )
		{
			return;
		}
		const float64 Axis[3] = { static_cast<float32>( Sum[0] / Length ), static_cast<float32>( Sum[1] / Length ), static_cast<float32>( Sum[2] / Length ) }; // 保存する精度の軸を使って下限を求める。
		const float64 AxisLength = NMath::Sqrt( LengthSquared( Axis ) ); // 保存時の丸めで生じた長さのずれ。
		float64 MinDot = 1.0; // 最も軸から離れた面の内積を保持する。
		for ( int32 Index = First; Index < End; Index += 3 )
		{
			float64 Normal[3]; // 保存する軸と比べる面の単位法線。
			if ( GetFaceNormal( Surface, Index, Normal ) == 0.0 )
			{
				return;
			}
			const float64 Dot = Axis[0] * Normal[0] + Axis[1] * Normal[1] + Axis[2] * Normal[2]; // 保存する軸と面法線の内積。
			MinDot = NMath::Min( MinDot, Dot / AxisLength );
		}
		constexpr float64 ConeMargin = 1.0e-6; // 単精度の丸めを含めても円錐が狭くならないよう内積を下げる。
		if ( MinDot > ConeMargin )
		{
			for ( int32 Component = 0; Component < 3; ++Component )
			{
				Meshlet.ConeAxis[Component] = static_cast<float32>( Axis[Component] );
			}
			Meshlet.ConeMinDot = static_cast<float32>( MinDot - ConeMargin );
			Meshlet.MinTriangleDoubleArea = NMath::NextAfter( static_cast<float32>( MinDoubleArea * ( 1.0 - ConeMargin ) ), 0.0f ); // 外積の誤差と単精度の丸めで実際の面積を上回らないようにする。
			Meshlet.bHasNormalCone = true;
		}
	}

	// 参照の番号を閉じたまとまりから消し、そのまとまりの境界を確定する。
	bool FinishMeshlet( const FStaticModelSurfaceData& Surface, FStaticModelMeshletData& Data, FStaticModelMeshlet& Meshlet, TArray<int32>& LocalByVertex )
	{
		const int32 First = static_cast<int32>( Meshlet.FirstVertexReference ); // 各頂点に割り当てた局所番号を戻す範囲。
		const int32 End = Data.VertexReferences.Num(); // 今回割り当てた参照が終わる位置。
		Meshlet.NumVertexReferences = static_cast<uint32>( End - First );
		if ( !ReserveFor( Data.Meshlets, Data.Meshlets.Num() + 1, Data ) || !BuildBounds( Surface.Vertices, Data.VertexReferences, Meshlet ) )
		{
			return false;
		}
		BuildNormalCone( Surface, Meshlet );
		for ( int32 Index = First; Index < End; ++Index )
		{
			LocalByVertex[static_cast<int32>( Data.VertexReferences[Index] )] = -1;
		}
		Data.Meshlets.Add( Meshlet );
		return true;
	}
}

bool NStaticModelMeshletBuilder::Build( const FStaticModelSurfaceData& Surface, const FStaticModelMeshletBuildSettings& Settings, FStaticModelMeshletData& Out )
{
	constexpr uint32 MaxLocalVertices = static_cast<uint32>( TNumericLimits<uint16>::Max() ) + 1; // 局所頂点番号の表現で収まる数。
	constexpr uint32 MaxTriangleCount = static_cast<uint32>( TNumericLimits<int32>::Max() ) / 3; // 配列の添字数に収まる三角形数。
	if ( Settings.MaxVertices < 3 || Settings.MaxVertices > MaxLocalVertices || Settings.MaxTriangles == 0 || Settings.MaxTriangles > MaxTriangleCount || Surface.Vertices.IsEmpty() || Surface.Indices.IsEmpty() || Surface.Sections.IsEmpty() )
	{
		return false;
	}
	int32 CoveredIndices = 0; // 材質範囲で検査済みの元の添字数。
	for ( const FStaticModelSurfaceSection& Section : Surface.Sections )
	{
		if ( Section.FirstIndex != CoveredIndices || Section.NumIndices <= 0 || Section.NumIndices % 3 != 0 || Section.NumIndices > Surface.Indices.Num() - CoveredIndices || Section.MaterialIndex < -1 || Section.MaterialIndex >= Surface.Materials.Num() )
		{
			return false;
		}
		CoveredIndices += Section.NumIndices;
	}
	if ( CoveredIndices != Surface.Indices.Num() )
	{
		return false;
	}
	const uint64 MinimumBytes = static_cast<uint64>( CoveredIndices ) * sizeof( uint16 ) + static_cast<uint64>( Surface.Sections.Num() ) * sizeof( FStaticModelMeshlet ) + sizeof( uint32 ); // 全添字、範囲ごとの最低 1 まとまり、少なくとも 1 個の頂点参照。
	if ( Settings.MaxBytes < MinimumBytes )
	{
		return false;
	}

	FStaticModelMeshletData Result; // 成功時にだけ出力へ渡す。
	Result.Settings = Settings;
	Result.LocalIndices.Reserve( CoveredIndices );
	Result.Meshlets.Reserve( Surface.Sections.Num() );
	TArray<int32> LocalByVertex; // 現在のまとまり内で割り当てた頂点番号。未割り当ては -1。
	LocalByVertex.Init( -1, Surface.Vertices.Num() );
	for ( int32 SectionIndex = 0; SectionIndex < Surface.Sections.Num(); ++SectionIndex )
	{
		const FStaticModelSurfaceSection& Section = Surface.Sections[SectionIndex]; // 混ぜずに分割する元の材質範囲。
		const int32 End = Section.FirstIndex + Section.NumIndices; // 次の材質範囲の先頭。
		FStaticModelMeshlet SectionTemplate; // 分割しても共有する材質と詳細度。個別範囲と境界だけが変わる。
		SectionTemplate.SectionIndex = SectionIndex;
		SectionTemplate.MaterialIndex = Section.MaterialIndex;
		SectionTemplate.LodIndex = Settings.LodIndex;
		FStaticModelMeshlet Meshlet = SectionTemplate; // 現在のまとまり。元の添字順を保つ。
		Meshlet.FirstIndex = static_cast<uint32>( Section.FirstIndex );
		Meshlet.FirstVertexReference = static_cast<uint32>( Result.VertexReferences.Num() );
		for ( int32 Index = Section.FirstIndex; Index < End; Index += 3 )
		{
			const uint32* Triangle = Surface.Indices.GetData() + Index; // 元の並びのまま扱う三つの頂点番号。
			uint32 NewVertices = 0; // 三角形を足すために必要な異なる新規の頂点数。
			for ( int32 Corner = 0; Corner < 3; ++Corner )
			{
				const uint32 Vertex = Triangle[Corner]; // 元の頂点列の番号。
				if ( Vertex >= static_cast<uint32>( Surface.Vertices.Num() ) )
				{
					return false;
				}
				if ( LocalByVertex[static_cast<int32>( Vertex )] < 0 && ( Corner == 0 || Vertex != Triangle[0] ) && ( Corner < 2 || Vertex != Triangle[1] ) )
				{
					++NewVertices;
				}
			}
			const uint32 ExistingVertices = static_cast<uint32>( Result.VertexReferences.Num() ) - Meshlet.FirstVertexReference; // 現在のまとまりがすでに使っている頂点数。
			if ( ExistingVertices + NewVertices > Settings.MaxVertices || Meshlet.NumIndices / 3 == Settings.MaxTriangles )
			{
				if ( !FinishMeshlet( Surface, Result, Meshlet, LocalByVertex ) )
				{
					return false;
				}
				Meshlet = SectionTemplate;
				Meshlet.FirstIndex = static_cast<uint32>( Index );
				Meshlet.FirstVertexReference = static_cast<uint32>( Result.VertexReferences.Num() );
			}
			for ( int32 Corner = 0; Corner < 3; ++Corner )
			{
				const uint32 Vertex = Triangle[Corner]; // 範囲を確認した元の頂点番号。
				int32& Local = LocalByVertex[static_cast<int32>( Vertex )]; // 該当するまとまり内の頂点番号。
				if ( Local < 0 )
				{
					if ( !ReserveFor( Result.VertexReferences, Result.VertexReferences.Num() + 1, Result ) )
					{
						return false;
					}
					Local = Result.VertexReferences.Num() - static_cast<int32>( Meshlet.FirstVertexReference );
					Result.VertexReferences.Add( Vertex );
				}
				Result.LocalIndices.Add( static_cast<uint16>( Local ) );
			}
			Meshlet.NumIndices += 3;
		}
		if ( !FinishMeshlet( Surface, Result, Meshlet, LocalByVertex ) )
		{
			return false;
		}
	}
	Result.Meshlets.Shrink();
	Result.VertexReferences.Shrink();
	Out = MoveTemp( Result );
	return true;
}
