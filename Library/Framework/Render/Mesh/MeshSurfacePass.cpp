// SPDX-License-Identifier: MIT
#include "MeshSurfacePass.h"
#include "MeshSurface.h"
#include "Library/Framework/Material/Material.h"

namespace
{
	// 一つの材質範囲を記録する。途中で失敗したら命令と面の設定をまとめて戻す。
	bool DrawSurface( FDrawContext& Draw, const FMeshSurface& Surface, const FMaterialSceneState& Scene, const FMatrix4x4& World, EDrawCulling Culling )
	{
		return Draw.TryRecord( [&]()
		{
			const EDrawCulling Previous = Draw.GetCulling(); // 次の物体にはこの面の設定を引き継がない。
			if ( Culling != Previous )
			{
				Draw.Culling( Culling );
			}
			if ( !Surface.Material->BeginSurface( Draw, Scene ) || !Surface.Material->DrawSurfaceMesh( Draw, Surface.Geometry, World, FColor32::White ) )
			{
				return false;
			}
			Surface.Material->EndSurface( Draw );
			if ( Culling != Previous )
			{
				Draw.Culling( Previous );
			}
			return true;
		} );
	}
}

CMeshSurfacePass::CMeshSurfacePass( const FMaterialSceneState& InScene ) : Scene( InScene )
{
}

bool CMeshSurfacePass::RecordSurface( FDrawContext& Draw, const TSharedPtr<const FMeshSurface>& Surface, const FMatrix4x4& World, bool bTwoSided )
{
	if ( !Surface || !Surface->Geometry.IsValid() || !Surface->Material || !Surface->Material->IsValid() )
	{
		return false;
	}
	const EDrawCulling Culling = bTwoSided ? EDrawCulling::None : Draw.GetCulling(); // 負の拡大で反転した向きもここで保持する。
	if ( Surface->Material->GetDefinition().SurfaceBlend != EMaterialSurfaceBlend::Translucent )
	{
		return DrawSurface( Draw, *Surface, Scene, World, Culling );
	}
	const float32 Depth = FVector3::Dot( Scene.CameraForward, World.TransformPoint( Surface->LocalCenter ) - Scene.CameraPosition ); // 配置の原点が同じでも面ごとに前後を決める。
	if ( !NMath::IsFinite( Depth ) )
	{
		return false;
	}
	Order.Add( { Depth, Order.Num(), Surfaces.Num(), false } );
	Surfaces.Add( { Surface, World, Culling } );
	return true;
}

void CMeshSurfacePass::AddBillboard( const FBillboard& Billboard, const FTransform& World )
{
	const float32 Depth = FVector3::Dot( Scene.CameraForward, World.Position - Scene.CameraPosition ); // 看板は基準点の奥行きを使う。
	if ( Billboard.bVisible && Billboard.Texture && NMath::IsFinite( Depth ) )
	{
		Order.Add( { Depth, Order.Num(), Boards.Num(), true } );
		Boards.Add( { Billboard, World } );
	}
}

void CMeshSurfacePass::RecordTranslucency( FDrawContext& Draw )
{
	if ( Order.IsEmpty() )
	{
		return;
	}
	Order.Sort( []( const FSortKey& A, const FSortKey& B ) { return A.Depth == B.Depth ? A.Ordinal < B.Ordinal : A.Depth > B.Depth; } );
	const FBlendState Previous = Draw.GetBlendState(); // 独自の合成方法も復元する。
	Draw.Depth( FDepthState::ReadOnly() );
	Draw.Blend( EDrawBlend::Alpha );
	for ( const FSortKey& Key : Order )
	{
		if ( Key.bBoard )
		{
			const auto& Item = Boards[Key.Index]; // 面より奥の看板も透明部分から見える。
			Item.Board.Record( Draw, Item.World );
		}
		else
		{
			const auto& Item = Surfaces[Key.Index]; // 描画に失敗した範囲だけを取り消す。
			DrawSurface( Draw, *Item.Surface, Scene, Item.World, Item.Culling );
		}
	}
	Draw.SetBlendState( Previous );
	Draw.Depth( FDepthState::Normal() );
	Order.Reset();
	Surfaces.Reset();
	Boards.Reset();
}
