// SPDX-License-Identifier: MIT
#include "MeshSurfacePass.h"
#include "MeshSurface.h"
#include "MeshRender.h"
#include "Library/Core/Collection/Optional.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Render/Draw/DrawScopes.h"
#include "Library/Framework/Render/Scene/WorldReflectionCapture.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Scene/SurfaceSceneCapture.h"
#include "Library/Framework/Material/Material.h"
#include "Library/Framework/Material/MaterialSceneDepth.h"

namespace
{
	constexpr float32 SharedOriginDistanceSquared = 0.0001f; // 同じ撮影位置を共有する距離と、自分の映り込みを省く距離をそろえる。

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
			if ( !Surface.Material->BeginSurface( Draw, Scene ) || !Surface.Material->DrawSurfaceMesh( Draw, Surface.Geometry, World, FColor32::White, Surface.bPlanarGlass ) )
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
	const EDrawCulling Culling = bTwoSided || Surface->bPlanarGlass ? EDrawCulling::None : Draw.GetCulling(); // 厚みのない板ガラスはどちらから見ても入口を一つ持つ。
	if ( Surface->Material->GetDefinition().SurfaceBlend != EMaterialSurfaceBlend::Translucent )
	{
		return DrawSurface( Draw, *Surface, Scene, World, Culling );
	}
	const FVector3 Offset = World.TransformPoint( Surface->LocalCenter ) - Scene.CameraPosition; // 撮影位置から材質の中心へ向かう差。
	const float32 Depth = FVector3::Dot( Scene.CameraForward, Offset ); // 配置の原点が同じでも面ごとに前後を決める。
	if ( !NMath::IsFinite( Depth ) )
	{
		return false;
	}
	const auto& Program = Surface->Material->GetProgram(); // ガラスは深度と色の両方を必要とする。
	if ( bReflectionView && Program.bUsesGlassTransmission && Offset.LengthSquared() <= SharedOriginDistanceSquared )
	{
		return true; // 同じ撮影位置を使うガラス自身だけを省く。不透明な元のメッシュにも戻さない。
	}
	FGlassPane Pane; // 頂点を動かす材質には変形前の箱を使わない。
	const bool bPeel = Program.bUsesGlassTransmission && !Program.bUsesWorldPositionOffset; // 深度記録と色の頂点が一致する面だけを対象にする。
	if ( bPeel && !ProjectGlass( *Surface, World, Pane ) )
	{
		return true;
	}
	if ( Program.bUsesOpaqueDepth && ( !bNeedsDepth || ( Program.bUsesGlassTransmission && !bNeedsColor ) ) )
	{
		auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // 用意できなければ元の形状と材質で描く。
		if ( View && ( !bReflectionView || View->GetDesc().bDepth ) && Capture && Assets && Capture->Prepare( *Assets, *View, true, Program.bUsesGlassTransmission ) )
		{
			bNeedsDepth = true;
			bNeedsColor |= Program.bUsesGlassTransmission;
		}
		else if ( !bReflectionView || Program.bUsesGlassTransmission )
		{
			return bReflectionView; // 専用深度のない撮影ではガラスを省き、水面は従来の深度なしで描く。
		}
	}
	if ( bPeel )
	{
		Pane.SurfaceIndex = Surfaces.Num();
		GlassPanes.Add( Pane );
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

void CMeshSurfacePass::RecordReflections( FDrawContext& Draw, const TCallable<bool( const FCamera&, int32, CMeshSurfacePass& )>& DrawScene, uint32 Revision )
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
			if ( Score > Best && ( Count == 0 || Score > SharedOriginDistanceSquared ) && NMath::IsFinite( Score ) )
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
	// 各方向で集めた半透明だけを残し、不透明な形状やモデルを二度走査しない。
	TOptional<FMaterialSceneState> Views[CWorldReflectionCapture::FaceCount]; // 撮影しないフレームでは状態を構築しない。
	TOptional<CMeshSurfacePass> Passes[CWorldReflectionCapture::FaceCount]; // 各パスが参照する状態より先に破棄する。
	const auto RecordFace = [&]( CWorldReflectionCapture::FFace& Face )
	{
		auto& Pass = Passes[Face.Index]; // 二度目の呼び出しでは一度目に収集した面をそのまま使う。
		if ( !Face.Background )
		{
			const int32 Size = Face.Target.GetDesc().Width; // 六面とも正方形。
			auto& State = Views[Face.Index].Emplace( Scene ); // 光と時刻を主画面と共有し、投影と視点は撮影用に置き換える。
			State.SetCamera( Face.Camera, FCameraViewport{ Size, Size } );
			// 主画面と撮影面は深度も画素位置も異なる。読み取る画像は撮影先で作り直す。
			State.ReflectionAtlas.Reset();
			State.OpaqueColor.Reset();
			State.OpaqueDepth.Reset();
			State.OpaqueDepthImage.Reset();
			State.GlassDepthImage.Reset();
			State.PreviousGlassDepthImage.Reset();
			State.WaterDepthRange = FVector2( 0.0f, 1.0f );
			auto& Surfaces = Pass.Emplace( State, &Face.Target, &Face.Capture, true ); // 撮影中は反射の更新を要求しない。
			if ( !DrawScene( Face.Camera, Size, Surfaces ) )
			{
				return false;
			}
			Face.bNeedsGlass = Surfaces.bNeedsColor;
			if ( Face.bNeedsGlass || Surfaces.Order.IsEmpty() )
			{
				return true;
			}
		}
		else
		{
			for ( auto& Item : Pass->Surfaces )
			{
				if ( Item.Surface->Material->GetProgram().bUsesGlassTransmission )
				{
					Item.ReflectionAtlas = Face.Background;
					Item.ReflectionOrigin = Face.Camera.Position;
				}
			}
		}
		FCameraScope Camera( Draw, Face.Camera ); // 看板の向きも撮影時のカメラに合わせる。
		if ( !Camera.IsPushed() )
		{
			return false;
		}
		return Pass->RecordTranslucency( Draw, Face.ReflectionLayer, &Face.LinearColor );
	};
	Reflections.Update( Draw, *Assets, *View, TArrayView<const FVector3>( Origins, Count ), Scene.FarPlane, Scene.Time, Revision, RecordFace );
	for ( auto& Item : Surfaces )
	{
		if ( Item.Surface->Material->GetProgram().bUsesGlassTransmission )
		{
			Item.ReflectionAtlas = Reflections.FindNearest( Item.World.TransformPoint( Item.Surface->LocalCenter ), Item.ReflectionOrigin );
		}
	}
}

bool CMeshSurfacePass::ProjectGlass( const FMeshSurface& Surface, const FMatrix4x4& World, FGlassPane& Pane ) const
{
	Pane.Nearest = Scene.FarPlane;
	Pane.Farthest = 0.0f;
	uint32 Outside = 63; // 六つの境界のうち全頂点が外側にあるもの。
	const auto& Extent = Surface.LocalExtent; // この材質だけの箱の半幅。
	for ( int32 Index = 0; Index < 8; ++Index )
	{
		const FVector3 Corner = Surface.LocalCenter + FVector3( Index & 1 ? Extent.x : -Extent.x, Index & 2 ? Extent.y : -Extent.y, Index & 4 ? Extent.z : -Extent.z ); // 箱の頂点。
		const FVector3 Position = World.TransformPoint( Corner ); // 負の拡大と回転を含む位置。
		const float32 Depth = FVector3::Dot( Scene.CameraForward, Position - Scene.CameraPosition ); // 正射影でも透視投影でも同じ前方距離。
		const FVector4 Clip = Scene.ViewProjection.Transform( FVector4( Position, 1.0f ) ); // 透視除算前に視野の外側を判定する。
		Pane.Nearest = NMath::Min( Pane.Nearest, Depth );
		Pane.Farthest = NMath::Max( Pane.Farthest, Depth );
		Outside &= ( Clip.x < -Clip.w ? 1u : 0u ) | ( Clip.x > Clip.w ? 2u : 0u ) | ( Clip.y < -Clip.w ? 4u : 0u ) | ( Clip.y > Clip.w ? 8u : 0u ) | ( Clip.z < 0.0f ? 16u : 0u ) | ( Clip.z > Clip.w ? 32u : 0u );
		if ( !( Clip.w > 0.0f ) || !NMath::IsFinite( Clip.x + Clip.y + Clip.w ) )
		{
			Pane.Left = Pane.Top = 0;
			Pane.Right = FGlassPane::Columns - 1;
			Pane.Bottom = FGlassPane::Rows - 1;
			continue;
		}
		const int32 X = static_cast<int32>( NMath::Clamp( ( Clip.x / Clip.w + 1.0f ) * ( FGlassPane::Columns * 0.5f ), 0.0f, static_cast<float32>( FGlassPane::Columns - 1 ) ) ); // 投影後の列。
		const int32 Y = static_cast<int32>( NMath::Clamp( ( Clip.y / Clip.w + 1.0f ) * ( FGlassPane::Rows * 0.5f ), 0.0f, static_cast<float32>( FGlassPane::Rows - 1 ) ) ); // 投影後の行。
		Pane.Left = NMath::Min( Pane.Left, X );
		Pane.Right = NMath::Max( Pane.Right, X );
		Pane.Top = NMath::Min( Pane.Top, Y );
		Pane.Bottom = NMath::Max( Pane.Bottom, Y );
	}
	return Outside == 0;
}

void CMeshSurfacePass::CountGlassLayers( TArrayView<FGlassPane> Group ) const
{
	int32 Counts[FGlassPane::Rows][FGlassPane::Columns] = {}; // 同じ区画に重なる入口の数。
	for ( const auto& Pane : Group )
	{
		const auto& Item = Surfaces[Pane.SurfaceIndex]; // 板を裏側から見た場合も一層だけ数える。
		const int32 Faces = Item.Culling == EDrawCulling::None && !Item.Surface->bPlanarGlass ? 2 : 1; // 立体の両面材質は二層まで見積もる。
		for ( int32 Y = Pane.Top; Y <= Pane.Bottom; ++Y )
		{
			for ( int32 X = Pane.Left; X <= Pane.Right; ++X )
			{
				Counts[Y][X] += Faces;
			}
		}
	}
	for ( auto& Pane : Group )
	{
		Pane.LastLayer = 0;
		for ( int32 Y = Pane.Top; Y <= Pane.Bottom; ++Y )
		{
			for ( int32 X = Pane.Left; X <= Pane.Right; ++X )
			{
				Pane.LastLayer = NMath::Max( Pane.LastLayer, Counts[Y][X] );
			}
		}
	}
}

TSharedPtr<CRenderTarget> CMeshSurfacePass::RecordGlassDepth( FDrawContext& Draw, TArrayView<const FGlassPane> Panes, int32 Slot, const TSharedPtr<CRenderTarget>& Previous ) const
{
	auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // この視点に必要なときだけ深度を用意する。
	const auto Culling = Draw.GetCulling(); // 鏡映した形状も色と同じ面を描く。
	const auto Depth = Assets ? Capture->BeginGlassLayer( Draw, *Assets, *View, Scene, Slot, Previous ) : nullptr; // 不透明面の距離は上書きしない。
	if ( !Depth )
	{
		return nullptr;
	}
	bool bComplete = true; // 全てのガラスを記録できた層だけを使う。
	for ( const auto& Pane : Panes )
	{
		const auto& Item = Surfaces[Pane.SurfaceIndex]; // 色と同じ候補だけを描く。
		Draw.Culling( Item.Culling );
		if ( !Item.Surface->Material->DrawSurfaceMesh( Draw, Item.Surface->Geometry, Item.World, FColor32::White, Item.Surface->bPlanarGlass ) )
		{
			bComplete = false;
			break;
		}
	}
	Draw.StopUsingShaderTexture( 0 );
	Depth->End( Draw );
	Draw.Culling( Culling );
	Draw.Depth( FDepthState::ReadOnly() );
	Draw.Blend( EDrawBlend::Alpha );
	return bComplete ? Depth->GetTarget() : nullptr;
}

bool CMeshSurfacePass::RecordGlass( FDrawContext& Draw, FMaterialSceneState& Background, int32 Index ) const
{
	const auto& Item = Surfaces[Index]; // 一つの配置で選んだ反射画像と撮影位置。
	Background.ReflectionAtlas = Item.ReflectionAtlas;
	Background.ReflectionOrigin = Item.ReflectionOrigin;
	return DrawSurface( Draw, *Item.Surface, Background, Item.World, Item.Culling );
}

bool CMeshSurfacePass::RecordGlassGroup( FDrawContext& Draw, FMaterialSceneState& Background, const CRenderTarget& ColorView, TArrayView<FGlassPane> Group, TArrayView<const int32> Water ) const
{
	// 異なる水面同士の順は変えず、変形後の画素が属する区間で一度だけ合成する。
	const auto DrawWater = [&]()
	{
		for ( const int32 Index : Water )
		{
			const auto& Item = Surfaces[Index]; // 水底の距離は全区間で同じ画像を参照する。
			if ( !DrawSurface( Draw, *Item.Surface, Background, Item.World, Item.Culling ) )
			{
				return false;
			}
		}
		return true;
	};
	CountGlassLayers( Group );
	// 各層の末尾から候補が減るように並べる。深度と色で同じ範囲を使う。
	NAlgo::Sort( Group.GetData(), Group.Num(), []( const FGlassPane& A, const FGlassPane& B ) { return A.LastLayer == B.LastLayer ? A.SurfaceIndex < B.SurfaceIndex : A.LastLayer > B.LastLayer; } );
	const bool bPeel = !Water.IsEmpty() || Group[0].LastLayer > 1; // 重なる相手がなければ背景色の取得だけでよい。
	int32 Count = Group.Num(); // 今回の層が存在し得る配置の数。
	for ( int32 Layer = 0; Count > 0; ++Layer )
	{
		const auto Active = Group.Slice( 0, Count ); // 前の層で尽きた配置を除く。
		if ( bPeel )
		{
			Background.PreviousGlassDepthImage = Background.GlassDepthImage;
			Background.GlassDepthImage = RecordGlassDepth( Draw, Active, Layer % 2, Layer == 0 ? Background.OpaqueDepthImage : Background.PreviousGlassDepthImage );
			if ( !Background.GlassDepthImage || !DrawWater() )
			{
				return false;
			}
		}
		if ( !Capture->RecordColor( Draw, ColorView ) )
		{
			return false;
		}
		Draw.Depth( FDepthState::ReadOnly() );
		for ( const auto& Pane : Active )
		{
			if ( !RecordGlass( Draw, Background, Pane.SurfaceIndex ) )
			{
				return false;
			}
		}
		while ( Count > 0 && Group[Count - 1].LastLayer <= Layer + 1 )
		{
			--Count;
		}
	}
	Background.PreviousGlassDepthImage = Background.GlassDepthImage;
	Background.GlassDepthImage.Reset();
	const bool bComplete = DrawWater(); // この群の一番手前のガラスから次の群との境界まで。
	Background.PreviousGlassDepthImage.Reset();
	return bComplete;
}

bool CMeshSurfacePass::RecordOrdered( FDrawContext& Draw, FMaterialSceneState* Background, const CRenderTarget* ColorView, TArrayView<FGlassPane> Panes ) const
{
	TArray<int32> Water; // 水面だけを奥からの順に集めておき、層ごとの全配置の走査を避ける。
	if ( !Panes.IsEmpty() )
	{
		for ( const FSortKey& Key : Order )
		{
			if ( !Key.bBoard )
			{
				const auto& Program = Surfaces[Key.Index].Surface->Material->GetProgram(); // 水底の距離を使う材質。
				if ( Program.bUsesOpaqueDepth && !Program.bUsesGlassTransmission )
				{
					Water.Add( Key.Index );
				}
			}
		}
	}
	int32 First = 0; // まだ合成していない一番奥のガラス。
	int32 Remaining = 0; // 今の群でまとめて描いた後続のガラス数。
	float32 FarLimit = 1.0f; // 直前の群との境界。水の範囲を隙間なくつなぐ。
	for ( const FSortKey& Key : Order )
	{
		if ( Key.bBoard )
		{
			const auto& Item = Boards[Key.Index]; // 面より奥の看板も透明部分から見える。
			Item.Board.Record( Draw, Item.World );
			continue;
		}
		const auto& Item = Surfaces[Key.Index]; // 通常の半透明は中心距離による順序を保つ。
		const auto& Program = Item.Surface->Material->GetProgram(); // 背景の距離を使わない材質は一度だけ描く。
		if ( !Program.bUsesOpaqueDepth || ( bReflectionView && !Background && !Program.bUsesGlassTransmission ) )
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
			if ( Panes.IsEmpty() )
			{
				DrawSurface( Draw, *Item.Surface, *Background, Item.World, Item.Culling );
			}
			continue;
		}
		if ( Panes.IsEmpty() || Program.bUsesWorldPositionOffset )
		{
			const bool bCopied = Capture->RecordColor( Draw, *ColorView ); // 変形前の深度を使えない面は配置順で描く。
			Draw.Depth( FDepthState::ReadOnly() );
			if ( bCopied )
			{
				RecordGlass( Draw, *Background, Key.Index );
			}
			continue;
		}
		if ( Remaining > 0 )
		{
			--Remaining;
			continue;
		}
		// 奥端の遠い順に、手前端と次の奥端が重なっている間だけ一つの群に含める。
		int32 End = First + 1; // 群の末尾の次。
		float32 Nearest = Panes[First].Nearest; // この群で最も手前に届く位置。
		while ( End < Panes.Num() && Panes[End].Farthest >= Nearest )
		{
			Nearest = NMath::Min( Nearest, Panes[End].Nearest );
			++End;
		}
		const float32 NearLimit = End < Panes.Num() ? ( Nearest * 0.5f + Panes[End].Farthest * 0.5f ) / Scene.FarPlane : 0.0f; // ガラスが存在しない隙間の中点で水面を区切る。
		Background->WaterDepthRange = FVector2( NearLimit, FarLimit );
		if ( !RecordGlassGroup( Draw, *Background, *ColorView, Panes.Slice( First, End - First ), Water ) )
		{
			return false;
		}
		FarLimit = NearLimit;
		Remaining = End - First - 1;
		First = End;
	}
	return true;
}

bool CMeshSurfacePass::RecordGlassReflection( FDrawContext& Draw, FMaterialSceneState& Background, const CRenderTarget& ReflectionLayer ) const
{
	// 完成した色を残し、屈折や水面が読み終えた撮影用の深度だけを引き継ぐ。
	if ( !View || !Draw.PushTargetWithDepth( ReflectionLayer.GetImageHandle(), View->GetImageHandle(), FColor32( 0, 0, 0, 0 ) ) )
	{
		return false;
	}
	Background.bCaptureGlassReflection = true;
	Draw.Depth( FDepthState::Normal() );
	Draw.Blend( EDrawBlend::Opaque );
	bool bRecorded = true; // 失敗した方向は六面まとめて前回の撮影結果に戻す。
	for ( int32 Index = 0; Index < Surfaces.Num(); ++Index )
	{
		const auto& Item = Surfaces[Index]; // 最も手前のガラスだけを深度検査で残す。
		if ( Item.Surface->Material->GetProgram().bUsesGlassTransmission && !RecordGlass( Draw, Background, Index ) )
		{
			bRecorded = false;
			break;
		}
	}
	Draw.PopTarget();
	return bRecorded;
}

void CMeshSurfacePass::RecordTranslucency( FDrawContext& Draw )
{
	RecordTranslucency( Draw, nullptr );
}

bool CMeshSurfacePass::RecordTranslucency( FDrawContext& Draw, const CRenderTarget* ReflectionLayer, const CRenderTarget** OutLinearColor )
{
	if ( Order.IsEmpty() )
	{
		return !ReflectionLayer;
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
	GlassPanes.Sort( []( const FGlassPane& A, const FGlassPane& B ) { return A.Farthest == B.Farthest ? A.SurfaceIndex < B.SurfaceIndex : A.Farthest > B.Farthest; } );
	const CRenderTarget* LinearColor = nullptr; // 色の変換前に反射と透過の比率を求めるため、合成直後の画像を借りる。
	const bool bLayered = Background && !GlassPanes.IsEmpty() && Draw.TryRecord( [&]()
	{
		auto State = Background.GetValue(); // 途中で失敗しても通常の描画へ層の情報を持ち越さない。
		return Capture->RecordLinearLayers( Draw, *View, [&]( const CRenderTarget& ColorView )
		{
			LinearColor = &ColorView != View ? &ColorView : nullptr;
			return RecordOrdered( Draw, &State, &ColorView, GlassPanes );
		} );
	} ); // 画像の確保や記録に失敗した場合に途中まで描いた色を残さない。
	if ( OutLinearColor )
	{
		*OutLinearColor = bLayered ? LinearColor : nullptr;
	}
	if ( !bLayered )
	{
		RecordOrdered( Draw, Background ? &Background.GetValue() : nullptr, View, {} );
	}
	const bool bRecorded = !ReflectionLayer || ( bReflectionView && bNeedsColor && Background && RecordGlassReflection( Draw, Background.GetValue(), *ReflectionLayer ) ); // 主画面は色の合成だけで終わる。
	Draw.SetBlendState( Previous );
	Draw.Depth( FDepthState::Normal() );
	bNeedsDepth = false;
	bNeedsColor = false;
	GlassPanes.Reset();
	Order.Reset();
	Surfaces.Reset();
	Boards.Reset();
	return bRecorded;
}
