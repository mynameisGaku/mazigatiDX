// SPDX-License-Identifier: MIT
#include "MeshSurfacePass.h"
#include "MeshSurface.h"
#include "MeshRender.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Scene/SurfaceSceneCapture.h"
#include "Library/Framework/Material/Material.h"
#include "Library/Framework/Material/MaterialSceneDepth.h"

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

CMeshSurfacePass::CMeshSurfacePass( const FMaterialSceneState& InScene, const CRenderTarget* InView, CSurfaceSceneCapture* InCapture, bool bInReflectionView ) : Scene( InScene ), View( InView ), Capture( InCapture ), bReflectionView( bInReflectionView )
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
	if ( bReflectionView && Program.bUsesGlassTransmission )
	{
		return true; // 撮影するガラス自身を映さず、元の不透明な形状にも戻さない。
	}
	if ( !bReflectionView && Program.bUsesOpaqueDepth && ( !bNeedsDepth || ( Program.bUsesGlassTransmission && !bNeedsColor ) ) )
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

void CMeshSurfacePass::RecordReflections( FDrawContext& Draw, const TCallable<bool( const FCamera&, int32 )>& DrawScene, uint32 Revision )
{
	if ( !bNeedsColor || bReflectionView || !View || !Capture || Scene.EnvironmentMap )
	{
		return;
	}
	auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // 画面外の反射が準備できない場合も通常のガラスは描く。
	if ( !Assets )
	{
		return;
	}
	FVector3 Sum = FVector3::Zero; // 一つの視点で全ガラスに共有する撮影位置。
	int32 Count = 0; // 水や看板を撮影位置の平均に含めない。
	for ( const auto& Item : Surfaces )
	{
		if ( Item.Surface->Material->GetProgram().bUsesGlassTransmission )
		{
			Sum += Item.World.TransformPoint( Item.Surface->LocalCenter );
			++Count;
		}
	}
	if ( Count > 0 )
	{
		ReflectionAtlas = Capture->RecordReflection( Draw, *Assets, *View, Sum / static_cast<float32>( Count ), Scene.FarPlane, Scene.Time, Revision, DrawScene );
	}
}

TSharedPtr<CRenderTarget> CMeshSurfacePass::RecordGlassDepth( FDrawContext& Draw ) const
{
	auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // この視点に必要なときだけ深度の作業領域を用意する。
	const auto Depth = Assets ? Capture->PrepareGlassDepth( *Assets, *View ) : nullptr; // 通常の深度と分けて水底を残す。
	if ( !Depth )
	{
		return nullptr;
	}
	const auto Previous = Draw.GetCulling(); // 鏡映したメッシュも色と同じ面を記録する。
	const auto Blend = Draw.GetBlendState(); // 深度の記録中だけ上書きに切り替える。
	const bool bComplete = Draw.TryRecord( [&]()
	{
		if ( !Depth->Begin( Draw, Scene ) )
		{
			return false;
		}
		for ( const auto& Item : Surfaces )
		{
			if ( Item.Surface->Material->GetProgram().bUsesGlassTransmission )
			{
				Draw.Culling( Item.Culling );
				if ( !Item.Surface->Material->DrawSurfaceMesh( Draw, Item.Surface->Geometry, Item.World, FColor32::White ) )
				{
					Depth->End( Draw );
					return false;
				}
			}
		}
		Depth->End( Draw );
		Draw.Culling( Previous );
		Draw.SetBlendState( Blend );
		return true;
	} ); // 途中まで書いた深度は使わない。
	return bComplete ? Depth->GetTarget() : nullptr;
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
			Background->ReflectionAtlas = ReflectionAtlas;
			if ( Surfaces.FindByPredicate( []( const FPlacedSurface& Item ) { const auto& Program = Item.Surface->Material->GetProgram(); return Program.bUsesOpaqueDepth && !Program.bUsesGlassTransmission; } ) )
			{
				Background->GlassDepthImage = RecordGlassDepth( Draw );
			}
		}
	}
	Draw.Depth( FDepthState::ReadOnly() );
	Draw.Blend( EDrawBlend::Alpha );
	const bool bSplitWater = Background && Background->GlassDepthImage; // ガラスと水の両方があるときだけ前後に分ける。
	const auto DrawWater = [&]( bool bFront )
	{
		Background->bInFrontOfGlass = bFront;
		for ( const FSortKey& Key : Order )
		{
			if ( !Key.bBoard )
			{
				const auto& Item = Surfaces[Key.Index]; // 複数の水面は従来の奥からの順を維持する。
				const auto& Program = Item.Surface->Material->GetProgram(); // 水深を使う表面だけ二回に分ける。
				if ( Program.bUsesOpaqueDepth && !Program.bUsesGlassTransmission )
				{
					DrawSurface( Draw, *Item.Surface, Background.GetValue(), Item.World, Item.Culling );
				}
			}
		}
	};
	if ( bSplitWater )
	{
		DrawWater( false );
	}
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
			if ( Program.bUsesOpaqueDepth && !bReflectionView && ( !Background || ( bSplitWater && !Program.bUsesGlassTransmission ) ) )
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
			DrawSurface( Draw, *Item.Surface, Program.bUsesOpaqueDepth && Background ? Background.GetValue() : Scene, Item.World, Item.Culling );
		}
	}
	if ( bSplitWater )
	{
		DrawWater( true );
	}
	Draw.SetBlendState( Previous );
	Draw.Depth( FDepthState::Normal() );
	bNeedsDepth = false;
	bNeedsColor = false;
	ReflectionAtlas.Reset();
	Order.Reset();
	Surfaces.Reset();
	Boards.Reset();
}
