// SPDX-License-Identifier: MIT
#include "MeshSurfacePass.h"
#include "MeshSurface.h"
#include "MeshRender.h"
#include "Library/Framework/Render/Scene/WorldReflectionCapture.h"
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
	Surfaces.Add( { Surface, World, Culling, nullptr, FVector3::Zero } );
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
	auto& Reflections = Capture->GetReflections(); // この視点以外の反射画像は使わない。
	FVector3 Origins[CWorldReflectionCapture::MaxProbes]; // カメラ寄りの一枚から、撮影済みの位置と離れた順に選ぶ。
	int32 Count = 0; // 水や看板は撮影位置に含めない。
	while ( Count < CWorldReflectionCapture::MaxProbes )
	{
		float32 Best = -1.0f; // 初回はカメラに近いほど、その後は既存の位置から遠いほど大きい。
		for ( const auto& Item : Surfaces )
		{
			if ( !Item.Surface->Material->GetProgram().bUsesGlassTransmission )
			{
				continue;
			}
			const FVector3 Center = Item.World.TransformPoint( Item.Surface->LocalCenter ); // この材質範囲だけの中心。
			float32 Score = Count == 0 ? 1.0f / ( 1.0f + ( Center - Scene.CameraPosition ).LengthSquared() ) : ( Center - Origins[0] ).LengthSquared(); // 候補と最寄りの撮影位置との距離の二乗。
			for ( int32 Index = 1; Index < Count; ++Index )
			{
				Score = NMath::Min( Score, ( Center - Origins[Index] ).LengthSquared() );
			}
			if ( Score > Best && ( Count == 0 || Score > 0.0001f ) && NMath::IsFinite( Score ) )
			{
				Best = Score;
				Origins[Count] = Center;
			}
		}
		if ( Best < 0.0f )
		{
			break;
		}
		++Count;
	}
	Reflections.Update( Draw, *Assets, *View, TArrayView<const FVector3>( Origins, Count ), Scene.FarPlane, Scene.Time, Revision, DrawScene );
	for ( auto& Item : Surfaces )
	{
		if ( Item.Surface->Material->GetProgram().bUsesGlassTransmission )
		{
			Item.ReflectionAtlas = Reflections.FindNearest( Item.World.TransformPoint( Item.Surface->LocalCenter ), Item.ReflectionOrigin );
		}
	}
}

int32 CMeshSurfacePass::CountGlassLayers() const
{
	constexpr int32 Columns = 16; // 画面の横方向の区画数。
	constexpr int32 Rows = 9; // 画面の縦方向の区画数。
	constexpr int32 MaxLayers = 4; // 同じ領域に集中したときの再描画の上限。
	int32 Counts[Rows][Columns] = {}; // 各区画で重なる箱の数。
	int32 Layers = 0; // どの区画でも不足しない層数。
	bool bWater = false; // 水面だけが重なる場合は一層でも前後に分ける。
	for ( const auto& Item : Surfaces )
	{
		const auto& Program = Item.Surface->Material->GetProgram(); // 水や通常の半透明は層数に含めない。
		if ( !Program.bUsesGlassTransmission )
		{
			bWater |= Program.bUsesOpaqueDepth;
			continue;
		}
		if ( Program.bUsesWorldPositionOffset )
		{
			return 0; // 頂点を移動するガラスには、動かす前の深度を使わない。
		}
		const auto& Extent = Item.Surface->LocalExtent; // 形状の八隅を画面へ投影する。
		uint32 Outside = 63; // 六つの境界のうち全頂点が外側にあるもの。画面外の箱は数えない。
		int32 Left = Columns, Right = -1, Top = Rows, Bottom = -1; // 箱を含む区画の端。
		for ( int32 Index = 0; Index < 8; ++Index )
		{
			const FVector3 Corner = Item.Surface->LocalCenter + FVector3( Index & 1 ? Extent.x : -Extent.x, Index & 2 ? Extent.y : -Extent.y, Index & 4 ? Extent.z : -Extent.z ); // 箱の頂点。
			const FVector4 Clip = Scene.ViewProjection.Transform( FVector4( Item.World.TransformPoint( Corner ), 1.0f ) ); // カメラの後ろを含む箱は全画面として扱う。
			Outside &= ( Clip.x < -Clip.w ? 1u : 0u ) | ( Clip.x > Clip.w ? 2u : 0u ) | ( Clip.y < -Clip.w ? 4u : 0u ) | ( Clip.y > Clip.w ? 8u : 0u ) | ( Clip.z < 0.0f ? 16u : 0u ) | ( Clip.z > Clip.w ? 32u : 0u );
			if ( !( Clip.w > 0.0f ) || !NMath::IsFinite( Clip.x + Clip.y + Clip.w ) )
			{
				Left = Top = 0;
				Right = Columns - 1;
				Bottom = Rows - 1;
				continue;
			}
			const int32 X = static_cast<int32>( NMath::Clamp( ( Clip.x / Clip.w + 1.0f ) * ( Columns * 0.5f ), 0.0f, static_cast<float32>( Columns - 1 ) ) ); // 投影後の列。
			const int32 Y = static_cast<int32>( NMath::Clamp( ( Clip.y / Clip.w + 1.0f ) * ( Rows * 0.5f ), 0.0f, static_cast<float32>( Rows - 1 ) ) ); // 投影後の行。
			Left = NMath::Min( Left, X );
			Right = NMath::Max( Right, X );
			Top = NMath::Min( Top, Y );
			Bottom = NMath::Max( Bottom, Y );
		}
		if ( Outside != 0 )
		{
			continue;
		}
		const int32 Faces = Item.Culling == EDrawCulling::None ? 2 : 1; // 両面材質が複数の板を含むときは二つ目の入口まで残す。
		for ( int32 Y = Top; Y <= Bottom; ++Y )
		{
			for ( int32 X = Left; X <= Right; ++X )
			{
				Counts[Y][X] += Faces;
				Layers = NMath::Max( Layers, Counts[Y][X] );
				if ( Layers > MaxLayers )
				{
					return 0; // 上限を超えても面を捨てず、配置順の合成に戻す。
				}
			}
		}
	}
	return bWater || Layers > 1 ? Layers : 0;
}

TSharedPtr<CRenderTarget> CMeshSurfacePass::RecordGlassDepth( FDrawContext& Draw, int32 Slot, const TSharedPtr<CRenderTarget>& Previous ) const
{
	auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // この視点に必要なときだけ深度を用意する。
	const auto Culling = Draw.GetCulling(); // 鏡映した形状も色と同じ面を描く。
	const auto Depth = Assets ? Capture->BeginGlassLayer( Draw, *Assets, *View, Scene, Slot, Previous ) : nullptr; // 不透明面の距離は上書きしない。
	if ( !Depth )
	{
		return nullptr;
	}
	bool bComplete = true; // 全てのガラスを記録できた層だけを使う。
	for ( const auto& Item : Surfaces )
	{
		if ( Item.Surface->Material->GetProgram().bUsesGlassTransmission )
		{
			Draw.Culling( Item.Culling );
			if ( !Item.Surface->Material->DrawSurfaceMesh( Draw, Item.Surface->Geometry, Item.World, FColor32::White ) )
			{
				bComplete = false;
				break;
			}
		}
	}
	Draw.StopUsingShaderTexture( 0 );
	Depth->End( Draw );
	Draw.Culling( Culling );
	Draw.Depth( FDepthState::ReadOnly() );
	Draw.Blend( EDrawBlend::Alpha );
	return bComplete ? Depth->GetTarget() : nullptr;
}

bool CMeshSurfacePass::RecordOrdered( FDrawContext& Draw, FMaterialSceneState* Background, int32 Layers ) const
{
	// 水面同士の描画順はそのままで、今の区間に入る画素だけを残す。
	const auto DrawWater = [&]()
	{
		for ( const FSortKey& Key : Order )
		{
			if ( Key.bBoard )
			{
				continue;
			}
			const auto& Item = Surfaces[Key.Index]; // 水底の距離は全区間で同じ画像を参照する。
			const auto& Program = Item.Surface->Material->GetProgram(); // ガラスと水面を区別する。
			if ( Program.bUsesOpaqueDepth && !Program.bUsesGlassTransmission && !DrawSurface( Draw, *Item.Surface, *Background, Item.World, Item.Culling ) )
			{
				return false;
			}
		}
		return true;
	};
	// 配置ごとに実際に撮影した位置と画像を対にして渡す。
	const auto DrawGlass = [&]( const FPlacedSurface& Item )
	{
		Background->ReflectionAtlas = Item.ReflectionAtlas;
		Background->ReflectionOrigin = Item.ReflectionOrigin;
		return DrawSurface( Draw, *Item.Surface, *Background, Item.World, Item.Culling );
	};
	int32 Layer = 0; // 描き終わった層の数。奥から順に進める。
	for ( const FSortKey& Key : Order )
	{
		if ( Key.bBoard )
		{
			const auto& Item = Boards[Key.Index]; // 面より奥の看板も透明部分から見える。
			Item.Board.Record( Draw, Item.World );
			continue;
		}
		const auto& Item = Surfaces[Key.Index]; // 透明な面と看板の基本順は中心の距離で決める。
		const auto& Program = Item.Surface->Material->GetProgram(); // 背景の距離を使わない材質は一度だけ描く。
		if ( !Program.bUsesOpaqueDepth || bReflectionView )
		{
			DrawSurface( Draw, *Item.Surface, Scene, Item.World, Item.Culling );
			continue;
		}
		if ( !Background )
		{
			continue;
		}
		if ( !Program.bUsesGlassTransmission )
		{
			if ( Layers == 0 )
			{
				DrawSurface( Draw, *Item.Surface, *Background, Item.World, Item.Culling );
			}
			continue;
		}
		if ( Layers == 0 )
		{
			const bool bCopied = Capture->RecordColor( Draw, *View ); // 通常の描画順では面ごとに背景を取り直す。
			Draw.Depth( FDepthState::ReadOnly() );
			if ( bCopied )
			{
				DrawGlass( Item );
			}
			continue;
		}
		// 両面の形状は一つの配置でも二層まで進める。空になった画素の深度はゼロのまま保つ。
		const int32 EndLayer = NMath::Min( Layers, Layer + ( Item.Culling == EDrawCulling::None ? 2 : 1 ) ); // この配置までに合成する層の終端。
		while ( Layer < EndLayer )
		{
			Background->PreviousGlassDepthImage = Background->GlassDepthImage;
			Background->GlassDepthImage = RecordGlassDepth( Draw, Layer % 2, Layer == 0 ? Background->OpaqueDepthImage : Background->PreviousGlassDepthImage );
			if ( !Background->GlassDepthImage || !DrawWater() || !Capture->RecordColor( Draw, *View ) )
			{
				return false;
			}
			Draw.Depth( FDepthState::ReadOnly() );
			for ( const auto& Glass : Surfaces )
			{
				if ( Glass.Surface->Material->GetProgram().bUsesGlassTransmission && !DrawGlass( Glass ) )
				{
					return false;
				}
			}
			++Layer;
		}
	}
	if ( Layers > 0 && Background )
	{
		Background->PreviousGlassDepthImage = Background->GlassDepthImage;
		Background->GlassDepthImage.Reset();
		return DrawWater(); // 最も手前のガラスより近い水面。
	}
	return true;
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
	const int32 Layers = bNeedsColor && Background ? CountGlassLayers() : 0; // 離れたガラスだけなら深度の追加描画は不要。
	const bool bLayered = Layers > 0 && Draw.TryRecord( [&]()
	{
		auto State = Background.GetValue(); // 途中で失敗しても通常の描画へ層の情報を持ち越さない。
		return RecordOrdered( Draw, &State, Layers );
	} ); // 画像の確保や記録に失敗した場合に途中まで描いた色を残さない。
	if ( !bLayered )
	{
		RecordOrdered( Draw, Background ? &Background.GetValue() : nullptr, 0 );
	}
	Draw.SetBlendState( Previous );
	Draw.Depth( FDepthState::Normal() );
	bNeedsDepth = false;
	bNeedsColor = false;
	Order.Reset();
	Surfaces.Reset();
	Boards.Reset();
}
