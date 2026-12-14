#include "EditorPicking.h"


#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/Asset/Model/StaticModelSurfaceData.h"
#include "Library/Framework/World/Definition/WorldHierarchy.h"
#include "Library/Framework/World/Runtime/WorldCollision.h"

bool NWorldEditor::RayVsShape( const FEditorRay& Ray, const FEditorShape& Shape, float32& OutT )
{
	switch ( Shape.Kind )
	{
	case EEditorShapeKind::Box: return RayVsOrientedBox( Ray, Shape.Center, Shape.Rotation, Shape.Half, OutT );
	case EEditorShapeKind::Sphere: return RayVsSphere( Ray, Shape.Center, Shape.Radius, OutT );
	case EEditorShapeKind::Capsule: return RayVsCapsule( Ray, Shape.A, Shape.B, Shape.Radius, OutT );
	case EEditorShapeKind::Quad: return RayVsQuad( Ray, Shape.Center, Shape.HalfRight, Shape.HalfUp, OutT );
	}
	return false;
}

namespace
{
	bool IsPickable( const FWorldObject& Object, const FEditorPickOptions& Options )
	{
		return Options.bPickDisabled || Object.bEnabled;
	}

	bool IsPickable( const FEditorShape& Shape, const FEditorPickOptions& Options )
	{
		if ( Options.bPickMaterial )
		{
			return Shape.Role == EEditorShapeRole::Model && Shape.Surface != FEditorShape::ESurface::None;
		}
		return Options.bPickColliders || Shape.Role != EEditorShapeRole::Collider;
	}
	// カメラが部屋の箱の内側にいても、前にある実際の壁は調べる。箱だけで選ぶ場合は従来どおり除く。
	bool IsInsideBox( const FEditorRay& Ray, const FEditorShape& Shape )
	{
		const FVector3 Local = Shape.Rotation.UnrotateVector( Ray.Origin - Shape.Center ); // 回転を戻した箱の中心からの差。
		return NMath::Abs( Local.x ) <= Shape.Half.x && NMath::Abs( Local.y ) <= Shape.Half.y && NMath::Abs( Local.z ) <= Shape.Half.z;
	}

	// 三角形を取れれば最も近い交点を計算する。面が無い場合だけ元の箱を代わりに使う。
	bool HitSurface( const FEditorRay& Ray, const FEditorShape& Shape, const FWorldObject& Object, const FTransform& Transform, const FEditorShapeContext& Context, bool bHitBox, bool bPickMaterial, FEditorHit& Hit )
	{
		if ( !bHitBox && !Shape.bApproximate && !IsInsideBox( Ray, Shape ) )
		{
			return false;
		}
		// 拡縮の逆変換後に方向を正規化しなければ、交点までの係数はワールドと共通になる。
		const FVector3& Scale = Transform.Scale; // 厚さを 0 にした面では逆拡縮が定義できない。
		const bool bFlat = Scale.x == 0.0f || Scale.y == 0.0f || Scale.z == 0.0f; // この場合だけ頂点側を拡縮する。
		const bool bReverse = ( ( Scale.x < 0.0f ) != ( Scale.y < 0.0f ) ) != ( Scale.z < 0.0f ); // 描画時と同じ表裏。
		const FVector3 Origin = bFlat ? Transform.Rotation.UnrotateVector( Ray.Origin - Transform.Position ) : Transform.InverseTransformPoint( Ray.Origin ); // 回転を戻した始点。
		const FVector3 Direction = bFlat ? Transform.InverseTransformDirection( Ray.Direction ) : Transform.InverseTransformVector( Ray.Direction ); // 同じ座標系での進み方。
		float32 Best = NMath::MaxFloat; // 光線の前方で一番近い交点。
		bool bHasTriangles = false; // 面を通らない場合と、そもそも面を取得できない場合を区別する。
		// ドロップ時は片面の裏側を除く。ローカル座標での向きは反転配置でも描画時と一致する。
		const auto Intersect = [&]( const FVector3& A, const FVector3& B, const FVector3& C, int32 Slot, bool bTwoSided )
		{
			bHasTriangles = true;
			float32 T = 0.0f; // この面との交点の係数。
			if ( NWorldEditor::RayVsTriangle( Origin, Direction, A, B, C, T ) && T > 0.0f && T < Best )
			{
				if ( bPickMaterial && !bTwoSided && FVector3::Dot( FVector3::Cross( B - A, C - A ), Direction ) >= 0.0f )
				{
					return;
				}
				Best = T;
				Hit.Surface = Shape.Surface;
				Hit.MaterialIndex = Slot;
			}
		};
		// つぶれた軸に沿う面も、残る二軸の面積があればドロップを受け付ける。
		const auto TestTriangle = [&]( const FVector3& A, const FVector3& B, const FVector3& C, int32 Slot, bool bTwoSided )
		{
			if ( bFlat )
			{
				Intersect( A * Scale, ( bReverse ? C : B ) * Scale, ( bReverse ? B : C ) * Scale, Slot, bTwoSided );
			}
			else
			{
				Intersect( A, B, C, Slot, bTwoSided );
			}
		};
		if ( Shape.Surface == FEditorShape::ESurface::EditMesh )
		{
			const FEditMesh& Mesh = Object.Mesh.GetValue(); // 描画時と同じ扇形で走査し、全頂点を複製しない。
			for ( int32 Face = 0; Face < Mesh.Faces.Num(); ++Face )
			{
				if ( !Mesh.IsFaceValid( Face ) )
				{
					continue;
				}
				const TArray<int32>& Indices = Mesh.Faces[Face].Indices; // 面を構成する頂点の並び。
				const int32 Slot = Mesh.Faces[Face].Material; // スロットを明示していない形状も 0 を使う。
				const bool bTwoSided = bPickMaterial && Mesh.GetMaterial( Slot ).bTwoSided; // 通常の選択では裏側からも選べる。
				for ( int32 i = 1; i + 1 < Indices.Num(); ++i )
				{
					TestTriangle( Mesh.Vertices[Indices[0]], Mesh.Vertices[Indices[i]], Mesh.Vertices[Indices[i + 1]], Slot, bTwoSided );
				}
			}
		}
		else if ( Context.Assets != nullptr )
		{
			const FString Path = Shape.Role == EEditorShapeRole::Collider ? NWorld::GetColliderMeshPath( Object ) : Object.Model.GetValue().Path; // 表示モデルまたは判定専用の形状。
			// 当たり判定用メッシュと描画用メッシュは頂点や面の順序が違うため、材質は描画用の範囲から求める。
			const auto* Data = bPickMaterial && Object.bEnabled && Object.Model->Clip.IsEmpty() ? Context.Assets->GetModelSurfaceData( Path ) : nullptr; // 変形中は静止時の面に割り当てない。
			if ( Data )
			{
				const uint32 Count = static_cast<uint32>( Data->Vertices.Num() ); // 面が参照できる頂点の上限。
				const auto Position = [&]( uint32 Index )
				{
					const float32* P = Data->Vertices[static_cast<int32>( Index )].Position; // 描画前のローカル座標。
					return FVector3( P[0], P[1], P[2] );
				};
				for ( const auto& Section : Data->Sections )
				{
					if ( Section.FirstIndex < 0 || Section.NumIndices < 3 || Section.FirstIndex > Data->Indices.Num() - Section.NumIndices )
					{
						continue;
					}
					const int32 Slot = Data->Materials.IsValidIndex( Section.MaterialIndex ) ? Section.MaterialIndex : INDEX_NONE; // 材質不明の面の奥に誤適用しない。
					const bool bTwoSided = Slot == INDEX_NONE || Data->Materials[Slot].bDoubleSided; // 元の材質による裏面の表示。
					const int32 Last = Section.FirstIndex + Section.NumIndices - 3; // 三つの添字を読める最後の位置。
					for ( int32 Index = Section.FirstIndex; Index <= Last; Index += 3 )
					{
						const uint32* Face = Data->Indices.GetData() + Index; // 対象の三角形。
						if ( Face[0] < Count && Face[1] < Count && Face[2] < Count )
						{
							TestTriangle( Position( Face[0] ), Position( Face[1] ), Position( Face[2] ), Slot, bTwoSided );
						}
					}
				}
			}
			else if ( const FEditorCollisionMesh* Mesh = Context.Assets->GetCollisionMesh( Path ) )
			{
				const uint32 Count = static_cast<uint32>( Mesh->Vertices.Num() ); // 外部データの添字上限。
				for ( int32 i = 0; i + 2 < Mesh->Indices.Num(); i += 3 )
				{
					const uint32* Face = Mesh->Indices.GetData() + i; // 一つの三角形。
					if ( Face[0] < Count && Face[1] < Count && Face[2] < Count )
					{
						TestTriangle( Mesh->Vertices[static_cast<int32>( Face[0] )], Mesh->Vertices[static_cast<int32>( Face[1] )], Mesh->Vertices[static_cast<int32>( Face[2] )], INDEX_NONE, true );
					}
				}
			}
		}
		if ( !bHasTriangles )
		{
			Hit.bProxy = true;
			return !bPickMaterial && bHitBox; // 材質指定では箱だけを表示面と見なさない。
		}
		Hit.Distance = Best;
		return Best < NMath::MaxFloat;
	}

	// 目に見える形を優先し、同じ種類の候補は手前から並べる。
	bool IsCloser( const FEditorHit& A, const FEditorHit& B )
	{
		return A.bProxy != B.bProxy ? !A.bProxy : A.Distance < B.Distance;
	}

}

TArray<FEditorHit> NWorldEditor::PickObjects( const FWorldDefinition& World, const FEditorRay& Ray, const FEditorShapeContext& Context, const FEditorPickOptions& Options )
{
	const TArray<FTransform> WorldTransforms = NWorld::ComputeAllWorldTransforms( World );
	TArray<FEditorHit> Hits;
	for ( int32 Index = 0; Index < World.Objects.Num(); ++Index )
	{
		const FWorldObject& Object = World.Objects[Index];
		if ( !IsPickable( Object, Options ) )
		{
			continue;
		}

		FEditorHit Best;
		bool bHit = false;
		for ( const FEditorShape& Shape : GatherShapes( Object, WorldTransforms[Index], Context ) )
		{
			if ( !IsPickable( Shape, Options ) || ( Options.bPickMaterial && !Object.bEnabled && Shape.Surface == FEditorShape::ESurface::Model ) )
			{
				continue;
			}
			if ( Shape.Role == EEditorShapeRole::Collider && Shape.Surface != FEditorShape::ESurface::None && ( NWorld::UsesEditMeshCollider( Object ) || ( Object.Model.IsSet() && NWorld::GetColliderMeshPath( Object ) == Object.Model.GetValue().Path ) ) )
			{
				continue; // 表示用と同じメッシュを二度走査しない。
			}
			FEditorHit Hit; // この図形での候補。
			Hit.ObjectId = Object.Id;
			Hit.Role = Shape.Role;
			Hit.bProxy = Shape.Role == EEditorShapeRole::Collider || ( Shape.Role == EEditorShapeRole::Model && Shape.Surface == FEditorShape::ESurface::None );
			const bool bHitShape = RayVsShape( Ray, Shape, Hit.Distance ); // まず簡易な形状で調べる。
			if ( Shape.Surface == FEditorShape::ESurface::None ? !bHitShape : !HitSurface( Ray, Shape, Object, WorldTransforms[Index], Context, bHitShape, Options.bPickMaterial, Hit ) )
			{
				continue;
			}
			if ( !bHit || IsCloser( Hit, Best ) )
			{
				Best = Hit;
				bHit = true;
			}
		}
		if ( bHit )
		{
			Hits.Add( Best );
		}
	}
	// 同じ距離なら、配列の順のまま
	Hits.StableSort( IsCloser );
	return Hits;
}

int32 NWorldEditor::PickNext( const TArray<FEditorHit>& Hits, int32 CurrentId )
{
	if ( Hits.IsEmpty() )
	{
		return WorldNoId;
	}
	for ( int32 i = 0; i < Hits.Num(); ++i )
	{
		if ( Hits[i].ObjectId == CurrentId )
		{
			return Hits[( i + 1 ) % Hits.Num()].ObjectId;
		}
	}
	return Hits[0].ObjectId;
}

TArray<int32> NWorldEditor::FindObjectsInRect( const FWorldDefinition& World, const FEditorShapeContext& Context, float32 X0, float32 Y0, float32 X1, float32 Y1,
											   const FEditorPickOptions& Options )
{
	TArray<int32> Result;
	if ( Context.Camera == nullptr )
	{
		return Result;
	}
	const float32 MinX = NMath::Min( X0, X1 ), MaxX = NMath::Max( X0, X1 );
	const float32 MinY = NMath::Min( Y0, Y1 ), MaxY = NMath::Max( Y0, Y1 );

	const TArray<FTransform> WorldTransforms = NWorld::ComputeAllWorldTransforms( World );
	for ( int32 Index = 0; Index < World.Objects.Num(); ++Index )
	{
		const FWorldObject& Object = World.Objects[Index];
		if ( !IsPickable( Object, Options ) )
		{
			continue;
		}
		for ( const FEditorShape& Shape : GatherShapes( Object, WorldTransforms[Index], Context ) )
		{
			FVector2 Pixel;
			if ( !IsPickable( Shape, Options ) || !Context.Camera->WorldToScreen( Context.Viewport, GetShapeCenter( Shape ), Pixel ) )
			{
				continue;
			}
			if ( Pixel.x >= MinX && Pixel.x <= MaxX && Pixel.y >= MinY && Pixel.y <= MaxY )
			{
				Result.Add( Object.Id );
				break;
			}
		}
	}
	return Result;
}

bool NWorldEditor::ComputeBoundingSphere( const FWorldDefinition& World, const TArray<int32>& Ids, const FEditorShapeContext& Context, FVector3& OutCenter, float32& OutRadius )
{
	const TArray<FTransform> WorldTransforms = NWorld::ComputeAllWorldTransforms( World );
	bool bAny = false;
	FVector3 Min( NMath::MaxFloat, NMath::MaxFloat, NMath::MaxFloat );
	FVector3 Max( -NMath::MaxFloat, -NMath::MaxFloat, -NMath::MaxFloat );
	for ( const int32 Id : Ids )
	{
		const int32 Index = World.FindIndexById( Id );
		if ( Index == INDEX_NONE )
		{
			continue;
		}
		FVector3 ObjectMin, ObjectMax;
		if ( !ComputeShapesBounds( GatherShapes( World.Objects[Index], WorldTransforms[Index], Context ), ObjectMin, ObjectMax ) )
		{
			continue;
		}
		Min = FVector3::Min( Min, ObjectMin );
		Max = FVector3::Max( Max, ObjectMax );
		bAny = true;
	}
	if ( !bAny )
	{
		return false;
	}
	OutCenter = ( Min + Max ) * 0.5f;
	OutRadius = ( Max - Min ).Length() * 0.5f;
	return true;
}
