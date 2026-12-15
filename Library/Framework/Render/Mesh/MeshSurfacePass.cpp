// SPDX-License-Identifier: MIT
#include "MeshSurfacePass.h"
#include "MeshSurface.h"
#include "MeshRender.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Scene/SurfaceSceneCapture.h"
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

bool CMeshSurfacePass::NeedsSceneInput( const FMeshRenderer& Mesh )
{
	for ( const auto& Batch : Mesh.Batches )
	{
		if ( Batch.Surface && Batch.Surface->Material && Batch.Surface->Material->GetProgram().bUsesOpaqueDepth )
		{
			return true;
		}
	}
	return false;
}

CMeshSurfacePass::CMeshSurfacePass( const FMaterialSceneState& InScene, const CRenderTarget* InView, CSurfaceSceneCapture* InCapture ) : Scene( InScene ), View( InView ), Capture( InCapture )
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
	const auto& Program = Surface->Material->GetProgram(); // ガラスは深度と色の両方を必要とする。
	if ( Program.bUsesOpaqueDepth && ( !bNeedsDepth || ( Program.bUsesGlassTransmission && !bNeedsColor ) ) )
	{
		auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // 用意できなければ元の形状と材質で描く。
		if ( !View || !Capture || !Assets || !Capture->Prepare( *Assets, *View, true, Program.bUsesGlassTransmission ) )
		{
			return false;
		}
		bNeedsDepth = true;
		bNeedsColor |= Program.bUsesGlassTransmission;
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
	TOptional<FMaterialSceneState> Background; // 背景の入力を持つ材質にだけ追加の画像を渡す。
	if ( bNeedsDepth && Capture->RecordDepth( Draw, *View, Scene.NearPlane, Scene.FarPlane, Scene.bOrthographic ) )
	{
		Background = Scene;
		Background->OpaqueDepthImage = Capture->GetDepth();
		if ( bNeedsColor )
		{
			Background->OpaqueColor = Capture->GetColor();
		}
	}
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
			const auto& Program = Item.Surface->Material->GetProgram(); // 水は距離だけを使い、ガラスは直前までの色を使う。
			if ( Program.bUsesOpaqueDepth && !Background )
			{
				continue;
			}
			if ( Program.bUsesGlassTransmission )
			{
				const bool bCopied = Capture->RecordColor( Draw, *View ); // 奥の半透明も含め、手前のガラスへ渡す。
				Draw.Depth( FDepthState::ReadOnly() );
				if ( !bCopied )
				{
					continue;
				}
			}
			DrawSurface( Draw, *Item.Surface, Program.bUsesOpaqueDepth ? Background.GetValue() : Scene, Item.World, Item.Culling );
		}
	}
	Draw.SetBlendState( Previous );
	Draw.Depth( FDepthState::Normal() );
	bNeedsDepth = false;
	bNeedsColor = false;
	Order.Reset();
	Surfaces.Reset();
	Boards.Reset();
}
