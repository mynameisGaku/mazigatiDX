
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Framework/Render/Draw/DrawCommand.h"
#include "Library/Core/Interfaces/Render/IDrawExecutor.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Core/Profiler/ProfilerScope.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Material/Material.h"
#include "Library/Framework/Render/Mesh/MeshSurfacePass.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/World/Editor/EditorPicking.h"
#include "Library/Framework/World/Runtime/WorldCollision.h"
#include "Library/Framework/World/Definition/WorldHierarchy.h"
#include "Library/Framework/World/Runtime/WorldRender.h"
#include "Library/Framework/World/Runtime/WorldPostProcess.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/State/Lighting.h"
#include "Library/Framework/Render/State/RenderState3D.h"
#include "Library/Framework/Render/Types/Vertex3D.h"

//=============================================================================
// ワールドエディタの 3D の視界（ビューポート）
//   - 3D の描画（描画先へのコマンドリスト）: 格子・モデル・ビルボード・目印・当たり判定の枠を、専用の画面に描き、ImGui の画像として出す。
//     モデルとビルボードは、実行時と同じ関数（FDrawContext、NWorld::MakeBillboard）で描くので、ゲームと見え方が同じになる。
//   - 重ね描き（ImGui）: 選択の枠・ギズモ・名前・矩形選択・軸の目印。奥行きに関係なく、いつも見える。
//   - 入力: カメラの操作・クリックと矩形での選択・ギズモのドラッグ・アセットのドロップ。選択やギズモの結果は CWorldEditorSession が決める。
//=============================================================================
namespace
{
	using FState = FWorldEditorState;
	using EMouseMode = FState::EMouseMode;

	constexpr float32 DragThreshold = 4.0f;   // これ以上動いたら、クリックでなく矩形選択

	FColor32 ToColor32( ImU32 Color )
	{
		return FColor32( static_cast<uint8>( ( Color >> IM_COL32_R_SHIFT ) & 0xFF ), static_cast<uint8>( ( Color >> IM_COL32_G_SHIFT ) & 0xFF ),
						 static_cast<uint8>( ( Color >> IM_COL32_B_SHIFT ) & 0xFF ), static_cast<uint8>( ( Color >> IM_COL32_A_SHIFT ) & 0xFF ) );
	}

	ImU32 WithAlpha( ImU32 Color, int32 Alpha )
	{
		return ( Color & ~IM_COL32_A_MASK ) | ( static_cast<ImU32>( NMath::Clamp( Alpha, 0, 255 ) ) << IM_COL32_A_SHIFT );
	}

	ImU32 AxisColor( int32 Axis ) { return Axis == 0 ? NWorldEditorUI::ColorAxisX : Axis == 1 ? NWorldEditorUI::ColorAxisY : NWorldEditorUI::ColorAxisZ; }

	void EnsureScreen( FState& S, int32 Width, int32 Height )
	{
		if ( S.ViewTarget.IsValid() && S.ViewWidth == Width && S.ViewHeight == Height )
		{
			return;
		}
		// 前の描画先を手放してから、新しい大きさで作る（同じ名前を使い回す）
		S.ViewTarget.Reset();
		S.PostTarget.Reset();
		CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
		if ( Assets == nullptr )
		{
			return;
		}
		FRenderTargetDesc Desc;
		Desc.Width = Width;
		Desc.Height = Height;
		Desc.bAlpha = false;
		Desc.bDepth = true;
		S.ViewTarget = Assets->CreateRenderTarget( "Editor/World/Viewport", Desc );
		S.ViewWidth = Width;
		S.ViewHeight = Height;
	}

	//=========================================================================
	// 3D の描画
	//=========================================================================
	// 視点の高さに応じた格子を地面に描く。遠方で線の間隔が狭くなるほど薄くし、十倍刻みの粗い線を残す。
	void RecordGrid( FDrawContext& Draw, const FEditorCamera& Camera, const FEditorViewport& View )
	{
		const FVector3 Eye = Camera.GetEye(); // 格子は注視点でなく視点直下を中心に広げる。
		const float32 Height = NMath::Abs( Eye.y ); // 地面からの高さ。
		if ( !View.IsValid() || Height < 0.0001f )
		{
			return;
		}
		constexpr int32 Half = 72; // 一段の線を左右に出す数。
		constexpr int32 Levels = 4; // 手前から遠方まで十倍ずつ間隔を変える。
		constexpr float32 Steps[] = { -1.0f, -0.5f, -0.2f, -0.06f, 0.0f, 0.06f, 0.2f, 0.5f, 1.0f }; // 線に沿って濃さを変える位置。
		constexpr int32 MaxVertices = 2 * ( 2 * Half + 1 ) * ( static_cast<int32>( sizeof( Steps ) / sizeof( Steps[0] ) ) - 1 ) * 2; // 縦横の各線を最大八区間に分ける。
		static_assert( FDrawPrimitive3DData::GetCommandWords( MaxVertices, 0 ) <= 65535, "grid must fit in one primitive command per level" );
		const float32 Pixels = static_cast<float32>( View.Height ) / ( 2.0f * NMath::Tan( View.FovY * 0.5f ) ); // 視点から一単位先での投影倍率。
		const float32 Range = NMath::Max( Height, Camera.Distance * 0.25f ); // 水平に近い視線でも粗い段を残す。
		float32 Cell = NMath::Pow( 10.0f, NMath::Floor( NMath::Log10( Range * 10.0f / Half ) ) ); // 最も細かい段の一目盛り。
		TArray<FVertex3D> Vertices; // 同じ段を一つの命令で描く。
		Vertices.Reserve( MaxVertices );

		// 背景の直後に描き、地面より下の物体も格子の深度で隠さない。
		const FBlendState PreviousBlend = Draw.GetBlendState(); // 続くアクターの描画に戻す。
		FDepthState Depth; // ワールド本体と同じ深度比較を使う。
		Depth.bWriteDepth = false;
		Draw.Depth( Depth );
		Draw.UseLighting( false );
		Draw.Blend( EDrawBlend::Alpha );
		for ( int32 Level = 0; Level < Levels; ++Level, Cell *= 10.0f )
		{
			Vertices.Reset();
			const float32 Radius = NMath::Min( Cell * Half, View.Far * 0.95f ); // 遠いクリップ面の手前で消す。
			for ( int32 Axis = 0; Axis < 2; ++Axis )
			{
				const bool bAlongX = Axis == 0; // X に沿う線は Z が一定。
				const float32 Along = bAlongX ? Eye.x : Eye.z; // 線の方向での視点の位置。
				const float32 Across = bAlongX ? Eye.z : Eye.x; // 線と直交する方向での視点の位置。
				const float32 Center = NMath::Round( Across / Cell ); // 原点を基準にした番号で目盛りを固定する。
				for ( int32 Offset = -Half; Offset <= Half; ++Offset )
				{
					const float32 Index = Center + static_cast<float32>( Offset ); // 十本目は次の段に任せて重ね描きを避ける。
					if ( Level + 1 < Levels && NMath::Fmod( Index, 10.0f ) == 0.0f )
					{
						continue;
					}
					const float32 Fixed = Index * Cell; // 線に沿って変化しない座標。
					const float32 Delta = Fixed - Across; // 視点からの横ずれ。
					const float32 Side = NMath::Sqrt( Height * Height + Delta * Delta ); // 視点から直線までの最短距離。
					if ( Side >= Radius )
					{
						continue;
					}
					FVertex3D Previous; // 直前の分割点。
					for ( const float32 Step : Steps )
					{
						const float32 Span = Radius * Step; // 線に沿った視点からの距離。
						const float32 Distance = NMath::Sqrt( Side * Side + Span * Span ); // 視点から分割点までの距離。
						const float32 Spacing = Pixels * Cell * Height / ( Distance * Side ); // 視線の傾きを含む画面上の線間隔の目安。
						const float32 Strength = 36.0f * NMath::SmoothStep( 2.0f, 18.0f, Spacing ) + 46.0f * NMath::SmoothStep( 28.0f, 160.0f, Spacing ); // 接近した線だけを強調する。
						const float32 Fade = 1.0f - NMath::SmoothStep( 0.45f, 1.0f, Distance / Radius ); // 表示範囲の端で消す。
						const uint8 Alpha = static_cast<uint8>( ( Index == 0.0f ? 195.0f : Strength ) * Fade + 0.5f ); // 座標軸の色を残す。
						const FColor32 Color = Index != 0.0f ? FColor32( 169, 198, 228, Alpha ) : ( bAlongX ? FColor32( 238, 98, 102, Alpha ) : FColor32( 81, 147, 255, Alpha ) ); // X は赤、Z は青。
						const FVector3 Position = bAlongX ? FVector3( Along + Span, 0, Fixed ) : FVector3( Fixed, 0, Along + Span ); // 地面上の分割点。
						const FVertex3D Current = FVertex3D::Make( Position, FVector3::Up, Color ); // 区間の終端。
						if ( Step != Steps[0] && ( Previous.Diffuse.a != 0 || Alpha != 0 ) )
						{
							Vertices.Add( Previous );
							Vertices.Add( Current );
						}
						Previous = Current;
					}
				}
			}
			if ( !Vertices.IsEmpty() )
			{
				Draw.Primitive3D( Vertices.GetData(), Vertices.Num(), EDrawPrimitive::Lines );
			}
		}
		Draw.SetBlendState( PreviousBlend );
		Draw.UseLighting( true );
		Depth.bWriteDepth = true;
		Draw.Depth( Depth );
	}

	// 当たり判定の色（凡例と同じ）
	FColor32 GetColliderColor( EEditorColliderDisplay Display )
	{
		switch ( Display )
		{
		case EEditorColliderDisplay::Solid: return FColor32( 80, 220, 110, 255 );
		case EEditorColliderDisplay::SolidForced: return FColor32( 200, 230, 80, 255 );
		case EEditorColliderDisplay::Trigger: return FColor32( 70, 200, 230, 255 );
		case EEditorColliderDisplay::Off: return FColor32( 130, 90, 90, 255 );
		case EEditorColliderDisplay::OffForced: return FColor32( 190, 80, 140, 255 );
		}
		return FColor32( 255, 255, 255, 255 );
	}

	// 1 フレームに描く、メッシュの当たり判定の三角形の数（全オブジェクトの合計）。多いと、線の数で重くなる
	constexpr int32 MeshWireTriangleBudget = 30000;

	void RecordWire( FDrawContext& Draw, const FEditorShape& Shape, const FColor32& Color )
	{
		TArray<FVector3> Lines;
		NWorldEditor::AppendShapeWireLines( Shape, 20, Lines );
		for ( int32 i = 0; i + 1 < Lines.Num(); i += 2 )
		{
			Draw.Line3D( Lines[i], Lines[i + 1], Color );
		}
	}

	// 入れ子のワールドの、描く形の置き場の鍵（オブジェクトの Id と区別できるよう、上位のビットを立てる。同じ内容は、同じ鍵で共有される）
	int32 MakeNestedMeshKey( const FString& PathKey, int32 ObjectId )
	{
		uint32 Hash = 2166136261u;
		for ( int32 i = 0; i < PathKey.Len(); ++i )
		{
			Hash = ( Hash ^ static_cast<uint32>( PathKey[i] ) ) * 16777619u;
		}
		Hash = ( Hash ^ static_cast<uint32>( ObjectId ) ) * 16777619u;
		return static_cast<int32>( 0x40000000u | ( Hash & 0x3FFFFFFFu ) );
	}

	// 入れ子のワールド（Prefab 部品）の中身を描く。HostIds は最上位から現在の親までの配置 Id。
	bool RecordPrefabContents( FDrawContext& Draw, FState& S, const FString& Path, const FTransform& Host, const TArray<int32>& HostIds, TArray<FString>& Stack, TSet<int32>& SeenMeshes, CMeshSurfacePass* Scene )
	{
		FAssetEditorInfo* Info = S.AssetInfo.Get();
		if ( Info == nullptr || Path.IsEmpty() || Stack.Num() >= WorldMaxPrefabDepth )
		{
			return false;
		}
		const FString Key = NWorld::NormalizeAssetPath( Path );
		for ( const FString& Visited : Stack )
		{
			if ( Visited == Key )
			{
				return false;
			}
		}
		const FWorldDefinition* Contents = Info->GetWorld( Path );
		if ( Contents == nullptr )
		{
			return false;
		}
		Stack.Add( Key );
		const TArray<FTransform> Transforms = NWorld::ComputeAllWorldTransforms( *Contents );
		for ( int32 i = 0; i < Contents->Objects.Num() && i < Transforms.Num(); ++i )
		{
			const FWorldObject& Object = Contents->Objects[i];
			if ( !Object.bEnabled )
			{
				continue;
			}
			const FTransform Placed = FTransform::Combine( Host, Transforms[i] );
			if ( Object.Mesh.IsSet() )
			{
				const int32 MeshKey = MakeNestedMeshKey( Key, Object.Id );
				SeenMeshes.Add( MeshKey );
				NWorldEditorUI::RecordMeshObject( S, Object, Placed, Draw, MeshKey, Scene );
			}
			if ( Object.Model.IsSet() )
			{
				// Prefab の親配置鎖へ leaf Id を加え、別配置の個体と分ける。
				FWorldEditorModelPreviewKey PreviewKey;
				PreviewKey.ObjectIds = HostIds;
				PreviewKey.ObjectIds.Add( Object.Id );
				NWorldEditorUI::RecordModelObject( S, PreviewKey, Placed, Draw, Scene );
			}
			if ( Object.Billboard.IsSet() )
			{
				if ( const TSharedPtr<CTexture> Texture = Info->GetTexture( Object.Billboard.GetValue().Texture ); Texture.IsValid() && Texture->GetHandle() >= 0 )
				{
					Scene->AddBillboard( NWorld::MakeBillboard( Object.Billboard.GetValue(), Texture ), Placed );
				}
			}
			if ( Object.Prefab.IsSet() )
			{
				// 子 Prefab の host Id を末尾へ加え、配置階層をそのまま保持する。
				TArray<int32> ChildHostIds = HostIds;
				ChildHostIds.Add( Object.Id );
				RecordPrefabContents( Draw, S, Object.Prefab.GetValue().Path, Placed, ChildHostIds, Stack, SeenMeshes, Scene );
			}
		}
		Stack.RemoveAt( Stack.Num() - 1 );
		return true;
	}

	// 主画面・小窓・反射で同じ配置を集める。半透明を描く時点は呼び出し元で決める。
	void RecordGeometry( FDrawContext& Draw, FState& S, bool bPreview, CMeshSurfacePass& Surfaces )
	{
		PROFILE_SCOPE_OWNER( NProfileCategory::Debug, "WorldEditor", "Geometry" );
		const FWorldDefinition& World = S.Session.Document.Get();
		FAssetEditorInfo* Info = S.AssetInfo.Get();
		const FEditorShapeContext Context = NWorldEditorUI::MakeShapeContext( S );

		int32 MeshTrianglesLeft = MeshWireTriangleBudget;
		if ( !bPreview )
		{
			S.bMeshWireTruncated = false;
			S.FrameShapes.Reset();
			S.FrameShapes.Reserve( World.Objects.Num() );
		}
		if ( !bPreview && S.bShowGrid )
		{
			RecordGrid( Draw, S.Session.Camera, S.View );
		}
		TSet<int32> SeenMeshes;

		for ( int32 Index = 0; Index < World.Objects.Num(); ++Index )
		{
			const FWorldObject& Object = World.Objects[Index];
			const FTransform& Placed = S.FrameTransforms[Index];
			TOptional<FEditorShape>* Box = nullptr; // 外部の配置やカメラ依存の目印には前の箱を使わない。
			if ( Object.Mesh.IsSet() )
			{
				auto& View = S.MeshViews.FindOrAdd( Object.Id ); // 親を動かした場合も文書の版が進む。
				// 入力後に小窓が先に新しい版を描いても、前の主画面の箱を残さない。
				if ( !View.Revision.IsSet() || View.Revision.GetValue() != S.Session.Document.GetRevision() )
				{
					View.SelectionBox.Reset();
				}
				Box = &View.SelectionBox;
			}
			if ( !bPreview )
			{
				S.FrameShapes.Add( NWorldEditor::GatherShapes( Object, Placed, Context, Box ) );
			}
			if ( S.HiddenInEditor.Contains( Object.Id ) || ( bPreview && !Object.bEnabled ) )
			{
				continue;
			}
			const bool bSelected = S.Session.IsSelected( Object.Id );
			bool bShownModel = false;
			bool bShownBoard = false;
			if ( Object.Mesh.IsSet() )
			{
				SeenMeshes.Add( Object.Id );
				if ( NWorldEditorUI::RecordMeshObject( S, Object, Placed, Draw, Object.Id, &Surfaces, S.Session.Document.GetRevision() ) )
				{
					bShownModel = true;
				}
			}
			if ( Object.Prefab.IsSet() && Object.bEnabled )
			{
				TArray<FString> Stack;
				// 配置元 Prefab を鎖の先頭にして、同一Prefabの複数配置を区別する。
				TArray<int32> HostIds;
				HostIds.Add( Object.Id );
				if ( RecordPrefabContents( Draw, S, Object.Prefab.GetValue().Path, Placed, HostIds, Stack, SeenMeshes, &Surfaces ) )
				{
					bShownModel = true;
				}
			}

			if ( Object.bEnabled && Info != nullptr )
			{
				if ( Object.Model.IsSet() )
				{
					// ルート配置は自身の Id だけで個体を識別する。
					FWorldEditorModelPreviewKey PreviewKey;
					PreviewKey.ObjectIds.Add( Object.Id );
					if ( NWorldEditorUI::RecordModelObject( S, PreviewKey, Placed, Draw, &Surfaces ) )
					{
						bShownModel = true;
					}
				}
				if ( Object.Billboard.IsSet() )
				{
					if ( const TSharedPtr<CTexture> Texture = Info->GetTexture( Object.Billboard.GetValue().Texture ); Texture.IsValid() && Texture->GetHandle() >= 0 )
					{
						Surfaces.AddBillboard( NWorld::MakeBillboard( Object.Billboard.GetValue(), Texture ), Placed );
						bShownBoard = true;
					}
				}
			}

			if ( bPreview )
			{
				continue; // 確認画像に選択やコライダーなどの目印を重ねない。
			}
			for ( const FEditorShape& Shape : S.FrameShapes[Index] )
			{
				switch ( Shape.Role )
				{
				case EEditorShapeRole::Model:
					// 読み込めない・無効なものは、枠で場所を示す
					if ( !bShownModel )
					{
						RecordWire( Draw, Shape, Object.bEnabled ? FColor32( 230, 70, 220, 255 ) : FColor32( 90, 90, 100, 255 ) );
					}
					break;
				case EEditorShapeRole::Billboard:
					if ( !bShownBoard )
					{
						RecordWire( Draw, Shape, Object.bEnabled ? FColor32( 230, 70, 220, 255 ) : FColor32( 90, 90, 100, 255 ) );
					}
					break;
				case EEditorShapeRole::Collider:
				{
					// C++ が作る判定は選択の枠と同じ層へ描き、表示用メッシュに埋もれないようにする。
					if ( !S.ShouldShowColliders( bSelected ) || Shape.bClassCollider )
					{
						break;
					}
					const FColor32 Color = GetColliderColor( NWorldEditor::ClassifyColliderDisplay( World.Settings, Object ) );
					// 編集メッシュを使う当たり判定は、面の縁を描く
					if ( NWorld::UsesEditMeshCollider( Object ) )
					{
						TArray<FVector3> Lines;
						const int32 NumFaces = NMath::Min( Object.Mesh.GetValue().GetNumFaces(), MeshTrianglesLeft );
						if ( !NWorldEditor::AppendEditMeshWireLines( Object.Mesh.GetValue(), Placed, NumFaces, Lines ) )
						{
							S.bMeshWireTruncated = true;
						}
						MeshTrianglesLeft -= NumFaces;
						for ( int32 i = 0; i + 1 < Lines.Num(); i += 2 )
						{
							Draw.Line3D( Lines[i], Lines[i + 1], Color );
						}
						break;
					}
					// メッシュの当たり判定は、三角形そのものを描く（出せなければ、モデルの大きさの箱）
					if ( Object.Collider.IsSet() && Object.Collider.GetValue().Shape == EWorldColliderShape::Mesh && Info != nullptr )
					{
						if ( const FEditorCollisionMesh* Mesh = Info->GetCollisionMesh( NWorld::GetColliderMeshPath( Object ) ) )
						{
							TArray<FVector3> Lines;
							const int32 NumTriangles = NMath::Min( Mesh->GetNumTriangles(), MeshTrianglesLeft );
							if ( !NWorldEditor::AppendMeshWireLines( *Mesh, Placed, NumTriangles, Lines ) )
							{
								S.bMeshWireTruncated = true;
							}
							MeshTrianglesLeft -= NumTriangles;
							for ( int32 i = 0; i + 1 < Lines.Num(); i += 2 )
							{
								Draw.Line3D( Lines[i], Lines[i + 1], Color );
							}
							break;
						}
					}
					RecordWire( Draw, Shape, Color );
					break;
				}
				case EEditorShapeRole::Sound:
				case EEditorShapeRole::Effect:
				case EEditorShapeRole::Marker:
				{
					// 向きがわかる、3 本の軸の十字
					const float32 R = Shape.Radius;
					const FQuaternion& Rotation = Placed.Rotation;
					Draw.Line3D( Placed.Position - Rotation.Rotate( FVector3::Right ) * R, Placed.Position + Rotation.Rotate( FVector3::Right ) * R, ToColor32( NWorldEditorUI::ColorAxisX ) );
					Draw.Line3D( Placed.Position - Rotation.Rotate( FVector3::Up ) * R, Placed.Position + Rotation.Rotate( FVector3::Up ) * R, ToColor32( NWorldEditorUI::ColorAxisY ) );
					Draw.Line3D( Placed.Position - Rotation.Rotate( FVector3::Forward ) * R, Placed.Position + Rotation.Rotate( FVector3::Forward ) * R, ToColor32( NWorldEditorUI::ColorAxisZ ) );
					break;
				}
				}
			}

			// 選んだ音の、聞こえる範囲
			if ( bSelected && Object.Sound.IsSet() )
			{
				FEditorShape Range;
				Range.Kind = EEditorShapeKind::Sphere;
				Range.Center = Placed.Position;
				Range.Radius = Object.Sound.GetValue().MinDistance;
				RecordWire( Draw, Range, FColor32( 255, 220, 90, 255 ) );
				Range.Radius = Object.Sound.GetValue().MaxDistance;
				RecordWire( Draw, Range, FColor32( 200, 140, 60, 255 ) );
			}
		}
		if ( !bPreview )
		{
			NWorldEditorUI::PruneMeshViews( S, SeenMeshes );
		}
	}

	// 各視点の深度を分け、反射を撮り終えてから主画面のガラスを描く。
	void RecordScene( FDrawContext& Draw, FState& S, bool bPreview, const FMaterialSceneState& View )
	{
		PROFILE_SCOPE_OWNER( NProfileCategory::Debug, "WorldEditor", "Scene" );
		CMeshSurfacePass Surfaces( View, bPreview ? S.CameraPreview.Get() : S.ViewTarget.Get(), bPreview ? &S.CameraCapture : &S.ViewCapture ); // 小窓の画像を反射の作業用に使わない。
		RecordGeometry( Draw, S, bPreview, Surfaces );
		Surfaces.RecordReflections( Draw, [&]( const FCamera& Camera, int32 Size, CMeshSurfacePass& Reflected )
		{
			PROFILE_SCOPE_OWNER( NProfileCategory::Debug, "WorldEditor", "Reflection" );
			const auto& Environment = S.Session.Document.Get().Settings.Environment; // 選択線やグリッドを含めず、同じ太陽と空を使う。
			NWorld::DrawSky( Draw, Environment, Size, Size, Camera );
			if ( !Draw.PushCamera( Camera ) )
			{
				return false;
			}
			Draw.Depth( FDepthState::Normal() );
			RecordGeometry( Draw, S, true, Reflected );
			Draw.PopCamera();
			return true;
		}, S.Session.Document.GetRevision() );
		Surfaces.RecordTranslucency( Draw );
	}

	// 主画面と選択カメラの描画を共通にし、色補正前後の画像だけ別々に保持する。
	void RenderScene( FState& S, const FCamera& ViewCamera, const FWorldCamera* PreviewLens, uint32 ViewId )
	{
		PROFILE_SCOPE_OWNER( NProfileCategory::Debug, "WorldEditor", "Render" );
		const bool bPreview = PreviewLens != nullptr; // 選択カメラの調整を中央の自由視点に反映しない。
		auto& Target = bPreview ? S.CameraPreview : S.ViewTarget; // 深度と色の描画先。
		auto& ColorTarget = bPreview ? S.CameraPost : S.PostTarget; // 色補正後の画像。
		auto& Material = bPreview ? S.CameraColor : S.PostMaterial; // 色補正で参照する画像を表示ごとに分ける。
		bool& bPost = bPreview ? S.bShowCameraPost : S.bShowPostTarget; // 失敗時は元の画像を表示する。
		bPost = false;
		auto* Executor = GetAppSubsystem<IDrawExecutor>(); // 描画先を持たない環境でも編集は続けられる。
		if ( !Executor || !Target || !ViewCamera.IsValid() )
		{
			return;
		}
		const int32 Width = Target->GetDesc().Width; // 実際の描画幅。
		const int32 Height = Target->GetDesc().Height; // 実際の描画高さ。
		const auto& World = S.Session.Document.Get(); // 姿勢と画面効果は同じ編集状態から決める。
		if ( !bPreview )
		{
			S.FrameTransforms = NWorld::ComputeAllWorldTransforms( World );
		}
		FWorldEnvironment PostSettings = NWorld::ResolvePostProcess( World, S.FrameTransforms, ViewCamera.Position ); // 描画先を開く前に露出とブルームを決める。
		if ( PreviewLens )
		{
			NWorld::BlendCameraPostProcess( PostSettings, PreviewLens->PostProcess );
		}
		const FWorldEnvironment& Environment = World.Settings.Environment; // 太陽と空は画面効果から独立させる。
		const FLight Light = NWorld::MakeSunLight( Environment ); // カメラを動かしても光の向きを変えない。
		const FLight Sky = NWorld::MakeSkyLight( Environment ); // 陰側を照らす拡散光。

		// 描画先・深度・カメラ・光を決めて、Record を記録する（1 回の実行。終わると、描画先・カメラ・光は元に戻る）
		const auto RecordInView = [&]( FDrawBuffer& Buffer, bool bClear, bool bWriteDepth, const auto& Record )
		{
			FDrawContext Draw( Buffer );
			const bool bPushed = NWorld::PushViewTarget( Draw, Target, PostSettings, ViewId ); // この表示の 3D 区間だけ変更する。
			if ( !bPushed )
			{
				return;
			}
			if ( bClear )
			{
				Draw.Clear( FColor32( 30, 36, 47, 255 ) );
				Draw.ClearDepth();
				NWorld::DrawSky( Draw, Environment, Width, Height, ViewCamera );
			}
			FDepthState DepthState;
			DepthState.bTestDepth = true;
			DepthState.bWriteDepth = bWriteDepth;
			Draw.Depth( DepthState );
			const bool bCamera = Draw.PushCamera( ViewCamera );
			Draw.DefaultLight( false );
			const bool bLight = Draw.PushLight( Light );
			const bool bSky = Draw.PushLight( Sky ); // 光を追加できた場合だけ、記録後に外す。
			Draw.UseLighting( bWriteDepth );
			Record( Draw );
			if ( bSky )
			{
				Draw.PopLight();
			}
			if ( bLight )
			{
				Draw.PopLight();
			}
			if ( bCamera )
			{
				Draw.PopCamera();
			}
			Draw.PopTarget();
		};

		if ( !bPreview )
		{
			// 二つの画面で再生時間を共有し、モデルや粒子を二度進めない。
			NWorldEditorUI::UpdateMeshMaterialPreviews( S, ImGui::GetIO().DeltaTime );
			NWorldEditorUI::UpdateModelMaterialPreviews( S, ImGui::GetIO().DeltaTime, Executor );
		}

		FDrawBuffer Buffer;
		Buffer.bShareShaderMeshes = true; // 主画面・反射の六面・深度に同じ頂点列を使う。
		RecordInView( Buffer, true, true, [&]( FDrawContext& Draw )
		{
			const FMaterialSceneState Scene = NWorld::MakeSurfaceScene( Environment, ViewCamera, Width, Height, static_cast<float32>( ImGui::GetTime() ) ); // 選択したカメラの小窓にも同じ材質を描く。
			RecordScene( Draw, S, bPreview, Scene );
		} );
		Executor->Execute( FDrawContext( Buffer ).GetCommands() );

		// エフェクトは、深度を書かない 2 回目で（半透明・加算の粒子が、後ろの粒子を隠さないように）。深度の比較は残るので、モデルの後ろでは隠れる
		if ( !bPreview )
		{
			NWorldEditorUI::UpdateEffectPreviews( S, ImGui::GetIO().DeltaTime );
		}
		if ( !S.EffectPreviews.IsEmpty() )
		{
			FDrawBuffer EffectBuffer;
			RecordInView( EffectBuffer, false, false, [&]( FDrawContext& Draw )
			{
				NWorldEditorUI::RecordEffectPreviews( S, Draw );
			} );
			Executor->Execute( FDrawSpan { EffectBuffer.Words.GetData(), EffectBuffer.Words.Num() } );
		}

		// 光と粒子の合成が終わった時点で、選択枠や操作軸を含めずに色を補正する。
		if ( !NWorld::HasPostProcess( PostSettings ) )
		{
			// 境界を往復しても毎回画像を作り直さず、表示は補正前に戻す。
			return;
		}
		if ( !ColorTarget )
		{
			CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>(); // サイズごとに一度だけ確保する。
			if ( !Assets )
			{
				return;
			}
			FRenderTargetDesc Desc; // 深度を参照しない全画面処理の出力先。
			Desc.Width = Width;
			Desc.Height = Height;
			Desc.bAlpha = false;
			Desc.bDepth = false;
			ColorTarget = Assets->CreateRenderTarget( bPreview ? "Editor/World/CameraColor" : "Editor/World/Color", Desc );
		}
		FDrawBuffer PostBuffer; // 処理できなければ記録分を捨てて元の画像を使う。
		FDrawContext Post( PostBuffer ); // ワールド以外の描画先に影響させない。
		if ( ColorTarget && Post.PushTarget( ColorTarget ) )
		{
			bPost = NWorld::DrawWorldPostProcess( Post, PostSettings, Target, Material, Width, Height );
			Post.PopTarget();
			if ( bPost )
			{
				Executor->Execute( FDrawSpan { PostBuffer.Words.GetData(), PostBuffer.Words.Num() } );
			}
		}
	}

	//=========================================================================
	// 重ね描き
	//=========================================================================
	struct FOverlay
	{
		FState& S;
		ImDrawList* DrawList;
		ImVec2 Origin;

		bool Project( const FVector3& P, ImVec2& Out ) const
		{
			FVector2 Pixel;
			if ( !S.Session.Camera.WorldToScreen( S.View, P, Pixel ) )
			{
				return false;
			}
			Out = ImVec2( Origin.x + Pixel.x, Origin.y + Pixel.y );
			return true;
		}

		void Line( const FVector3& A, const FVector3& B, ImU32 Color, float32 Thickness ) const
		{
			FVector2 PA, PB;
			if ( !S.Session.Camera.ProjectSegment( S.View, A, B, PA, PB ) )
			{
				return;
			}
			DrawList->AddLine( ImVec2( Origin.x + PA.x, Origin.y + PA.y ), ImVec2( Origin.x + PB.x, Origin.y + PB.y ), Color, Thickness );
		}

		void Wire( const FEditorShape& Shape, ImU32 Color, float32 Thickness ) const
		{
			TArray<FVector3> Lines;
			NWorldEditor::AppendShapeWireLines( Shape, 24, Lines );
			for ( int32 i = 0; i + 1 < Lines.Num(); i += 2 )
			{
				Line( Lines[i], Lines[i + 1], Color, Thickness );
			}
		}

		void Label( const FVector3& P, const FString& Text, ImU32 Color ) const
		{
			ImVec2 Position;
			if ( !Project( P, Position ) )
			{
				return;
			}
			DrawList->AddText( ImVec2( Position.x + 8.0f, Position.y - 18.0f ), IM_COL32( 0, 0, 0, 200 ), UI_TEXT( Text ) );
			DrawList->AddText( ImVec2( Position.x + 7.0f, Position.y - 19.0f ), Color, UI_TEXT( Text ) );
		}
	};

	bool IsActiveOrHover( const FState& S, EEditorGizmoHandle Handle )
	{
		const CWorldEditorSession& Session = S.Session;
		return Session.IsGizmoDragging() ? Session.GetGizmoDrag().GetHandle() == Handle : S.HoverHandle == Handle;
	}

	void DrawArrowHead( const FOverlay& O, const ImVec2& From, const ImVec2& To, ImU32 Color )
	{
		const ImVec2 Delta( To.x - From.x, To.y - From.y );
		const float32 Length = NMath::Sqrt( Delta.x * Delta.x + Delta.y * Delta.y );
		if ( Length < 4.0f )
		{
			return;
		}
		const ImVec2 Direction( Delta.x / Length, Delta.y / Length );
		const ImVec2 Perpendicular( -Direction.y, Direction.x );
		const ImVec2 Tip( To.x + Direction.x * 12.0f, To.y + Direction.y * 12.0f );
		O.DrawList->AddTriangleFilled( Tip, ImVec2( To.x + Perpendicular.x * 5.5f, To.y + Perpendicular.y * 5.5f ), ImVec2( To.x - Perpendicular.x * 5.5f, To.y - Perpendicular.y * 5.5f ), Color );
	}

	// 複数選択に非表示の項目が混じると全体を誤って動かせるため、描画と当たり判定を一緒に止める。
	bool CanUseGizmo( const FState& S )
	{
		if ( !S.bShowGizmo || S.HiddenInEditor.IsEmpty() )
		{
			return S.bShowGizmo;
		}
		for ( const int32 Id : S.Session.GetSelection() )
		{
			if ( S.HiddenInEditor.Contains( Id ) )
			{
				return false;
			}
		}
		return true;
	}

	void DrawGizmo( const FOverlay& O )
	{
		FState& S = O.S;
		CWorldEditorSession& Session = S.Session;
		FEditorGizmoFrame Frame;
		if ( !CanUseGizmo( S ) || !Session.GetGizmoFrame( S.View, Frame ) )
		{
			return;
		}
		ImDrawList* DL = O.DrawList;

		ImVec2 Center;
		if ( !O.Project( Frame.Origin, Center ) )
		{
			return;
		}

		if ( Session.GizmoMode == EEditorGizmoMode::Rotate )
		{
			const float32 Radius = NWorldEditor::GetGizmoRingRadius( Frame );
			const FVector3 ToCamera = Session.Camera.GetEye() - Frame.Origin;
			for ( int32 Axis = 0; Axis < 3; ++Axis )
			{
				const bool bHighlight = IsActiveOrHover( S, GetGizmoAxisHandle( Axis ) );
				const ImU32 Color = bHighlight ? NWorldEditorUI::ColorHighlight : AxisColor( Axis );
				const FVector3 U = Frame.Axes[( Axis + 1 ) % 3], V = Frame.Axes[( Axis + 2 ) % 3];
				constexpr int32 Segments = 64;
				FVector3 Previous = Frame.Origin + U * Radius;
				for ( int32 i = 1; i <= Segments; ++i )
				{
					const float32 Angle = NMath::TWO_PI * static_cast<float32>( i ) / static_cast<float32>( Segments );
					const FVector3 Point = Frame.Origin + ( U * NMath::Cos( Angle ) + V * NMath::Sin( Angle ) ) * Radius;
					const bool bFront = FVector3::Dot( Point - Frame.Origin, ToCamera ) >= 0.0f;
					O.Line( Previous, Point, bFront ? Color : WithAlpha( Color, 70 ), bFront ? ( bHighlight ? 4.0f : 3.0f ) : 1.0f );
					Previous = Point;
				}
			}
			DL->AddCircleFilled( Center, 3.0f, IM_COL32( 230, 230, 230, 255 ) );
			return;
		}

		const bool bScale = Session.GizmoMode == EEditorGizmoMode::Scale;
		if ( !bScale )
		{
			// 面の取っ手
			for ( int32 Normal = 0; Normal < 3; ++Normal )
			{
				FVector3 Corners[4];
				NWorldEditor::GetGizmoPlaneCorners( Frame, Normal, Corners );
				ImVec2 Points[4];
				bool bAll = true;
				for ( int32 i = 0; i < 4; ++i )
				{
					bAll = bAll && O.Project( Corners[i], Points[i] );
				}
				if ( !bAll )
				{
					continue;
				}
				const bool bHighlight = IsActiveOrHover( S, GetGizmoPlaneHandle( Normal ) );
				const ImU32 Color = bHighlight ? NWorldEditorUI::ColorHighlight : AxisColor( Normal );
				DL->AddConvexPolyFilled( Points, 4, WithAlpha( Color, bHighlight ? 120 : 70 ) );
				DL->AddPolyline( Points, 4, WithAlpha( Color, 220 ), ImDrawFlags_Closed, 1.5f );
			}
		}
		for ( int32 Axis = 0; Axis < 3; ++Axis )
		{
			FVector3 Start, End;
			NWorldEditor::GetGizmoAxisSegment( Frame, Axis, Start, End );
			ImVec2 PA, PB;
			if ( !O.Project( Start, PA ) || !O.Project( End, PB ) )
			{
				continue;
			}
			const bool bHighlight = IsActiveOrHover( S, GetGizmoAxisHandle( Axis ) );
			const ImU32 Color = bHighlight ? NWorldEditorUI::ColorHighlight : AxisColor( Axis );
			DL->AddLine( PA, PB, Color, bHighlight ? 4.0f : 3.0f );
			if ( bScale )
			{
				DL->AddRectFilled( ImVec2( PB.x - 5.0f, PB.y - 5.0f ), ImVec2( PB.x + 5.0f, PB.y + 5.0f ), Color );
			}
			else
			{
				DrawArrowHead( O, PA, PB, Color );
			}
		}
		const bool bFree = IsActiveOrHover( S, EEditorGizmoHandle::Free );
		const ImU32 CenterColor = bFree ? NWorldEditorUI::ColorHighlight : IM_COL32( 235, 235, 235, 255 );
		if ( bScale )
		{
			DL->AddRectFilled( ImVec2( Center.x - 6.0f, Center.y - 6.0f ), ImVec2( Center.x + 6.0f, Center.y + 6.0f ), CenterColor );
		}
		else
		{
			DL->AddCircleFilled( Center, 5.5f, CenterColor );
		}
	}

	void DrawDragReadout( const FOverlay& O )
	{
		CWorldEditorSession& Session = O.S.Session;
		if ( !Session.IsGizmoDragging() )
		{
			return;
		}
		const FEditorGizmoDelta& Delta = Session.GetGizmoDelta();
		FString Text;
		switch ( Session.GizmoMode )
		{
		case EEditorGizmoMode::Translate: Text = FString::Printf( NEditorCulture::Text( "移動  %+.2f  %+.2f  %+.2f", "move  %+.2f  %+.2f  %+.2f" ), Delta.Translation.x, Delta.Translation.y, Delta.Translation.z ); break;
		case EEditorGizmoMode::Rotate: Text = FString::Printf( NEditorCulture::Text( "回転  %+.1f°", "rotate  %+.1f deg" ), Delta.AngleRadians * NMath::RAD2DEG ); break;
		case EEditorGizmoMode::Scale: Text = Delta.Scale.x == Delta.Scale.y && Delta.Scale.y == Delta.Scale.z ? FString::Printf( NEditorCulture::Text( "拡縮  x%.2f", "scale  x%.2f" ), Delta.Scale.x ) : FString::Printf( NEditorCulture::Text( "拡縮  x%.2f  x%.2f  x%.2f", "scale  x%.2f  x%.2f  x%.2f" ), Delta.Scale.x, Delta.Scale.y, Delta.Scale.z ); break;
		}
		const ImVec2 Mouse = ImGui::GetIO().MousePos;
		const ImVec2 Position( Mouse.x + 16.0f, Mouse.y + 18.0f );
		const ImVec2 Size = ImGui::CalcTextSize( UI_TEXT( Text ) );
		O.DrawList->AddRectFilled( ImVec2( Position.x - 4.0f, Position.y - 2.0f ), ImVec2( Position.x + Size.x + 4.0f, Position.y + Size.y + 2.0f ), IM_COL32( 0, 0, 0, 190 ), 3.0f );
		O.DrawList->AddText( Position, NWorldEditorUI::ColorHighlight, UI_TEXT( Text ) );
	}

	// 左下にカメラと同じ向きの三軸を表示する。ゲーム内の Y 上向き座標をそのまま伝える。
	void DrawAxesWidget( const FOverlay& O, const ImVec2& Size )
	{
		const FEditorCamera& Camera = O.S.Session.Camera; // 操作中の向きを投影に使う。
		const float32 Unit = ImGui::GetFontSize() / 14.0f; // 画面倍率に合わせた目盛り。
		const float32 Inset = NMath::Min( 37 * Unit, NMath::Min( Size.x, Size.y ) * 0.42f ); // 小さな画面でも文字を切らない。
		const ImVec2 Base( O.Origin.x + Inset, O.Origin.y + Size.y - Inset ); // 三軸が交差する点。
		const char* Names[3] = { "X", "Y", "Z" }; // 各軸の正方向。
		const FVector3 Axes[3] = { FVector3::Right, FVector3::Up, FVector3::Forward }; // ワールド上の基底。
		const ImU32 Shadow = IM_COL32( 8, 10, 13, 175 ); // 明るい背景でも読めるように縁を暗くする。
		for ( int32 Axis = 0; Axis < 3; ++Axis )
		{
			const float32 X = FVector3::Dot( Axes[Axis], Camera.GetRight() ) * Inset; // 正方向を画面の横軸に投影した長さ。
			const float32 Y = -FVector3::Dot( Axes[Axis], Camera.GetUp() ) * Inset; // 画面の下が正なので符号を反転する。
			const ImVec2 Tip( Base.x + X * 0.61f, Base.y + Y * 0.61f ); // 文字を覆わない線の終点。
			O.DrawList->AddLine( Base, Tip, Shadow, 3.2f * Unit );
			O.DrawList->AddLine( Base, Tip, AxisColor( Axis ), 1.8f * Unit );
			const float32 LabelSize = 11 * Unit; // 軸名はほかの画面表示よりも小さくする。
			const ImVec2 Pos( Base.x + X * 0.79f - LabelSize * 0.34f, Base.y + Y * 0.79f - LabelSize * 0.5f ); // 終点の少し先に文字を置く。
			O.DrawList->AddText( ImGui::GetFont(), LabelSize, ImVec2( Pos.x + 1, Pos.y + 1 ), Shadow, Names[Axis] );
			O.DrawList->AddText( ImGui::GetFont(), LabelSize, Pos, AxisColor( Axis ), Names[Axis] );
		}
	}

	// カメラを選んでいる間だけ、ゲームの縦横比と配置したレンズで小さい確認画像を描く。
	void DrawCameraPreview( FState& S, ImDrawList* Draw, const ImVec2& Start, const ImVec2& End, float32 Line, uint32 ViewRevision )
	{
		const auto& World = S.Session.Document.Get(); // 選択後の削除や Undo を反映する。
		const auto* Selected = World.FindObject( S.Session.GetPrimary() ); // 複数選択でも最後の一台だけを表示する。
		if ( !Selected || !Selected->Camera.IsSet() || !Selected->Camera->IsValid() || S.HiddenInEditor.Contains( Selected->Id ) || !S.ViewTarget || S.FrameTransforms.Num() != World.Objects.Num() || S.FrameShapes.Num() != World.Objects.Num() || Start.x >= End.x )
		{
			S.CameraPreview.Reset();
			S.CameraCapture = {};
			S.CameraPost.Reset();
			S.CameraColor.Reset();
			return;
		}
		if ( ViewRevision != S.Session.Document.GetRevision() )
		{
			// カメラとその子を同じ編集状態から撮影し、反射にも古い姿勢を残さない。
			S.FrameTransforms = NWorld::ComputeAllWorldTransforms( World );
		}
		const FCamera Camera = Selected->Camera->MakeCamera( NWorld::ComputeWorldTransform( World, Selected->Id ) ); // 親の移動や回転を含む再生時と同じ計算。
		if ( !Camera.IsValid() )
		{
			return;
		}
		if ( !S.CameraPreview )
		{
			auto* Assets = GetAppSubsystem<CAssetSubsystem>(); // 描画資源の所有者。
			if ( !Assets )
			{
				return;
			}
			FRenderTargetDesc Desc; // 長辺の上限を固定し、パネルを動かしても作り直さない。
			Desc.Width = NMath::Max( 1, static_cast<int32>( 384.0f * NMath::Min( S.CameraAspect, 1.0f ) + 0.5f ) );
			Desc.Height = NMath::Max( 1, static_cast<int32>( 384.0f / NMath::Max( S.CameraAspect, 1.0f ) + 0.5f ) );
			Desc.bAlpha = false;
			Desc.bDepth = true;
			S.CameraPreview = Assets->CreateRenderTarget( "Editor/World/Camera", Desc );
		}
		if ( !S.CameraPreview )
		{
			return;
		}
		RenderScene( S, Camera, &Selected->Camera.GetValue(), static_cast<uint32>( Selected->Id ) );
		const auto& Display = S.bShowCameraPost ? S.CameraPost : S.CameraPreview; // 色補正のないワールドでは元の画像を使う。
		Draw->AddRectFilled( ImVec2( Start.x - 2, Start.y - Line ), ImVec2( End.x + 2, End.y + 2 ), IM_COL32( 15, 15, 15, 245 ), 3.0f );
		Draw->PushClipRect( ImVec2( Start.x, Start.y - Line ), End, true );
		Draw->AddText( ImVec2( Start.x + 4, Start.y - Line + 3 ), Selected->Camera->bAutoActivate ? NWorldEditorUI::ColorPrimary : IM_COL32_WHITE, *Selected->Name );
		Draw->AddImage( NDebugUI::GetImGuiTexture( Display->GetImageHandle().Value ), Start, End );
		Draw->PopClipRect();
	}

	// 箱は編集画面だけに重ねる。内部の物体をクリックできるよう、面は選択判定に使わない。
	void DrawVolumeFrame( const FOverlay& Overlay, const FTransform& Pose, const FWorldPostProcessVolume& Volume, bool bSelected )
	{
		if ( Volume.bUnbound || !Volume.IsValid() )
		{
			return;
		}
		const ImU32 Color = bSelected ? NWorldEditorUI::ColorPrimary : IM_COL32( 177, 132, 225, 158 ); // 非選択時は細い紫色で示す。
		const FVector3& Half = Volume.HalfExtent; // 拡大前の各面までの距離。
		FVector3 Corners[8]; // 各ビットで X、Y、Z の正負を表す。
		for ( int32 Index = 0; Index < 8; ++Index )
		{
			Corners[Index] = Pose.TransformPoint( FVector3( ( Index & 1 ) ? Half.x : -Half.x, ( Index & 2 ) ? Half.y : -Half.y, ( Index & 4 ) ? Half.z : -Half.z ) );
			for ( int32 Bit = 1; Bit <= 4; Bit *= 2 )
			{
				if ( Index & Bit )
				{
					Overlay.Line( Corners[Index], Corners[Index - Bit], Color, bSelected ? 1.8f : 1.0f );
				}
			}
		}
	}

	// 親の回転とレンズに合わせ、短い四角すいでカメラの向きと撮影範囲を示す。
	void DrawCameraFrame( const FOverlay& Overlay, const FTransform& Pose, const FWorldCamera& Lens, bool bSelected )
	{
		if ( !Lens.IsValid() )
		{
			return;
		}
		const float32 Depth = bSelected ? 1.5f : 0.35f; // 画面から遠い面を実寸で描いて編集の邪魔をしない。
		const float32 Height = NMath::Tan( Lens.FovY * 0.5f ) * Depth; // 奥の四角形の半分の高さ。
		const FVector3 Center = Pose.Position + Pose.GetForward() * Depth; // 前方の中心。
		const FVector3 X = Pose.GetRight() * ( Height * Overlay.S.CameraAspect ); // ゲーム画面の横幅。
		const FVector3 Y = Pose.GetUp() * Height; // ロールを含む上方向。
		const FVector3 Corners[] = { Center - X - Y, Center - X + Y, Center + X + Y, Center + X - Y }; // 時計回りの四隅。
		const ImU32 Color = bSelected ? NWorldEditorUI::ColorPrimary : IM_COL32( 120, 185, 232, 190 ); // 選択した一台を強調する。
		for ( int32 Index = 0; Index < 4; ++Index )
		{
			Overlay.Line( Pose.Position, Corners[Index], Color, 1.2f );
			Overlay.Line( Corners[Index], Corners[( Index + 1 ) % 4], Color, 1.2f );
		}
		Overlay.Line( Center + Y - X * 0.2f, Center + Y * 1.25f, Color, 1.5f );
		Overlay.Line( Center + Y * 1.25f, Center + Y + X * 0.2f, Color, 1.5f );
	}

	// 十字の横に適用範囲を表示する。右端では左に回し、長い素材名も表示領域内で折り返す。
	void DrawDropLabel( const FOverlay& O, const ImVec2& Size, const ImVec2& Position )
	{
		const char* Text = *O.S.DropPreviewName; // 物体の名前と適用するスロット・個数。
		const float32 Width = NMath::Max( 1.0f, Size.x - 24.0f ); // 背景と画面端の余白を空ける。
		const ImVec2 Extent = ImGui::CalcTextSize( Text, nullptr, false, Width ); // 折り返し後の実際の文字列の大きさ。
		const float32 Right = O.Origin.x + Size.x - Extent.x - 10.0f; // 右端に収まる文字の開始位置。
		const float32 Left = Position.x + 22.0f <= Right ? Position.x + 22.0f : Position.x - Extent.x - 22.0f; // 十字に重ならない側を選ぶ。
		const float32 Top = O.Origin.y + 6.0f; // 小さなビューポートでも上下の限界を逆転させない。
		const float32 Bottom = NMath::Max( Top, O.Origin.y + Size.y - Extent.y - 6.0f ); // 下端でも背景を残す。
		const ImVec2 Start( NMath::Clamp( Left, O.Origin.x + 10.0f, Right ), NMath::Clamp( Position.y - Extent.y * 0.5f, Top, Bottom ) ); // カーソルの高さに合わせる。
		O.DrawList->AddRectFilled( ImVec2( Start.x - 6.0f, Start.y - 4.0f ), ImVec2( Start.x + Extent.x + 6.0f, Start.y + Extent.y + 4.0f ), IM_COL32( 18, 18, 18, 238 ), 3.0f );
		O.DrawList->AddText( ImGui::GetFont(), ImGui::GetFontSize(), Start, NWorldEditorUI::ColorHighlight, Text, nullptr, Width );
	}

	void DrawOverlay( FState& S, ImDrawList* DrawList, const ImVec2& Origin, const ImVec2& Size )
	{
		PROFILE_SCOPE_OWNER( NProfileCategory::Debug, "WorldEditor", "Overlay" );
		const FOverlay O { S, DrawList, Origin };
		const FWorldDefinition& World = S.Session.Document.Get();
		DrawList->PushClipRect( Origin, ImVec2( Origin.x + Size.x, Origin.y + Size.y ), true );

		// 選択の枠（主な選択は明るく）・名前
		for ( int32 Index = 0; Index < World.Objects.Num() && Index < S.FrameShapes.Num(); ++Index )
		{
			const FWorldObject& Object = World.Objects[Index];
			if ( S.HiddenInEditor.Contains( Object.Id ) )
			{
				continue;
			}
			const bool bSelected = S.Session.IsSelected( Object.Id );
			if ( Object.PostProcessVolume.IsSet() && Index < S.FrameTransforms.Num() )
			{
				DrawVolumeFrame( O, S.FrameTransforms[Index], Object.PostProcessVolume.GetValue(), bSelected );
			}
			if ( Object.Camera.IsSet() && Index < S.FrameTransforms.Num() )
			{
				DrawCameraFrame( O, S.FrameTransforms[Index], Object.Camera.GetValue(), bSelected );
			}
			const bool bHover = Object.Id == S.HoverObjectId && !bSelected && S.MouseMode == EMouseMode::None;
			const TArray<FEditorShape>& Shapes = S.FrameShapes[Index];
			for ( const FEditorShape& Shape : Shapes )
			{
				if ( Shape.Role == EEditorShapeRole::Collider )
				{
					if ( !S.ShouldShowColliders( bSelected ) )
					{
						continue;
					}
					if ( Shape.bClassCollider )
					{
						// クラス由来の球は実際のメッシュと重なるため、奥側の輪郭も表示する。
						const auto Color = GetColliderColor( Object.bEnabled ? NWorldEditor::ClassifyColliderDisplay( World.Settings, Object, true ) : EEditorColliderDisplay::Off ); // 標準の判定と同じ凡例。
						O.Wire( Shape, IM_COL32( Color.r, Color.g, Color.b, bSelected ? 255 : 205 ), bSelected ? 2.0f : 1.25f );
						continue;
					}
				}
				if ( bSelected )
				{
					O.Wire( Shape, Object.Id == S.Session.GetPrimary() ? NWorldEditorUI::ColorPrimary : NWorldEditorUI::ColorSelected, 2.0f );
				}
				else if ( bHover )
				{
					O.Wire( Shape, IM_COL32( 255, 255, 255, 170 ), 1.5f );
				}
			}

			const bool bMarker = !Shapes.IsEmpty() && ( Shapes[0].Role == EEditorShapeRole::Marker || Shapes[0].Role == EEditorShapeRole::Sound || Shapes[0].Role == EEditorShapeRole::Effect );
			if ( !Shapes.IsEmpty() && ( bSelected || bHover || ( S.bShowNames && bMarker ) ) )
			{
				const ImU32 Color = bSelected ? NWorldEditorUI::ColorPrimary : bHover ? IM_COL32( 255, 255, 255, 255 ) : IM_COL32( 205, 210, 225, 235 );
				O.Label( NWorldEditor::GetShapeCenter( Shapes[0] ), Object.Name.IsEmpty() ? FString::Printf( "#%d", Object.Id ) : Object.Name, Color );
			}
		}

		DrawGizmo( O );
		if ( S.Session.IsMeshEditing() )
		{
			NWorldEditorUI::DrawMeshOverlay( S, DrawList, Origin );
		}

		// アセットを置く場所
		if ( S.bHasDropPreview )
		{
			ImVec2 Position;
			if ( O.Project( S.DropPreviewPosition, Position ) )
			{
				DrawList->AddCircle( Position, 11.0f, NWorldEditorUI::ColorHighlight, 24, 2.0f );
				DrawList->AddLine( ImVec2( Position.x - 15.0f, Position.y ), ImVec2( Position.x + 15.0f, Position.y ), NWorldEditorUI::ColorHighlight, 1.5f );
				DrawList->AddLine( ImVec2( Position.x, Position.y - 15.0f ), ImVec2( Position.x, Position.y + 15.0f ), NWorldEditorUI::ColorHighlight, 1.5f );
				DrawDropLabel( O, Size, Position );
			}
		}

		// 矩形選択
		if ( S.MouseMode == EMouseMode::Marquee )
		{
			const ImVec2 Mouse = ImGui::GetIO().MousePos;
			const ImVec2 A( Origin.x + S.PressPosition.x, Origin.y + S.PressPosition.y );
			DrawList->AddRectFilled( A, Mouse, IM_COL32( 255, 200, 80, 40 ) );
			DrawList->AddRect( A, Mouse, IM_COL32( 255, 200, 80, 220 ) );
		}

		DrawDragReadout( O );
		DrawAxesWidget( O, Size );
		DrawList->PopClipRect();

		// 当たり判定の凡例（色の意味）
		if ( S.bShowAllColliders || S.bMeshWireTruncated )
		{
			float32 Y = Origin.y + ImGui::GetFontSize() * 1.5f + 12.0f; // 上に重なる操作ボタンの下に並べる。
			for ( const EEditorColliderDisplay Display : { EEditorColliderDisplay::Solid, EEditorColliderDisplay::SolidForced, EEditorColliderDisplay::Trigger, EEditorColliderDisplay::Off, EEditorColliderDisplay::OffForced } )
			{
				const FColor32 Color = GetColliderColor( Display );
				DrawList->AddRectFilled( ImVec2( Origin.x + 8.0f, Y + 3.0f ), ImVec2( Origin.x + 18.0f, Y + 11.0f ), IM_COL32( Color.r, Color.g, Color.b, 255 ) );
				const char* Caption = nullptr; // 判定の種類と、個別の指定によるものかを示す。
				switch ( Display )
				{
				case EEditorColliderDisplay::Solid: Caption = NEditorCulture::Text( "有効", "On" ); break;
				case EEditorColliderDisplay::SolidForced: Caption = NEditorCulture::Text( "有効（個別）", "On (override)" ); break;
				case EEditorColliderDisplay::Trigger: Caption = NEditorCulture::Text( "トリガー", "Trigger" ); break;
				case EEditorColliderDisplay::Off: Caption = NEditorCulture::Text( "無効", "Off" ); break;
				case EEditorColliderDisplay::OffForced: Caption = NEditorCulture::Text( "無効（個別）", "Off (override)" ); break;
				default: Caption = NWorldEditor::GetColliderDisplayLabel( Display ); break;
				}
				DrawList->AddText( ImVec2( Origin.x + 24.0f, Y ), IM_COL32( 200, 205, 220, 190 ), Caption );
				Y += ImGui::GetTextLineHeightWithSpacing();
			}
			if ( S.bMeshWireTruncated )
			{
				DrawList->AddText( ImVec2( Origin.x + 8.0f, Y ), IM_COL32( 255, 190, 90, 230 ), NEditorCulture::Text( "三角形が多いため一部だけ表示", "Mesh outlines truncated" ) );
			}
		}
	}

	//=========================================================================
	// 入力
	//=========================================================================
	void UpdateHover( FState& S, const FEditorRay& Ray, const FWorldEditorInput& Input )
	{
		CWorldEditorSession& Session = S.Session;
		S.HoverHandle = EEditorGizmoHandle::None;
		S.HoverObjectId = WorldNoId;
		S.HoverMeshHit = FEditMeshHit();
		FEditorGizmoFrame Frame;
		if ( CanUseGizmo( S ) && Session.GetGizmoFrame( S.View, Frame ) )
		{
			S.HoverHandle = NWorldEditor::HitTestGizmo( Frame, Session.GizmoMode, Ray );
		}
		if ( S.HoverHandle != EEditorGizmoHandle::None )
		{
			return;
		}
		// 編集メッシュの編集中は、オブジェクトでなく、メッシュの要素を指す
		if ( Session.IsMeshEditing() )
		{
			if ( const FEditMesh* Mesh = Session.GetEditedMesh() )
			{
				S.HoverMeshHit = NWorldEditor::PickMeshElement( *Mesh, Session.GetEditedWorldTransform(), Session.Camera, S.View, Input.MouseX, Input.MouseY, Session.GetMeshElement() );
			}
			return;
		}
		S.HoverObjectId = Session.GetClickCandidate( Ray, NWorldEditorUI::MakeShapeContext( S ), !Input.bCtrl && !Input.bShift );
	}

	CWorldEditorSession::ESelectMode GetSelectMode( const FWorldEditorInput& Input )
	{
		if ( Input.bCtrl )
		{
			return CWorldEditorSession::ESelectMode::Toggle;
		}
		if ( Input.bShift )
		{
			return CWorldEditorSession::ESelectMode::Add;
		}
		return CWorldEditorSession::ESelectMode::Replace;
	}

	// ImGui の入力から、写しを作る
	FWorldEditorInput CaptureInput( const FState& S, const ImVec2& Origin, bool bHovered )
	{
		if ( S.bUseInputOverride )
		{
			return S.InputOverride;
		}
		const ImGuiIO& IO = ImGui::GetIO();
		FWorldEditorInput Input;
		Input.MouseX = IO.MousePos.x - Origin.x;
		Input.MouseY = IO.MousePos.y - Origin.y;
		Input.MouseDeltaX = IO.MouseDelta.x;
		Input.MouseDeltaY = IO.MouseDelta.y;
		Input.Wheel = IO.MouseWheel;
		Input.bLeftDown = ImGui::IsMouseDown( ImGuiMouseButton_Left );
		Input.bMiddleDown = ImGui::IsMouseDown( ImGuiMouseButton_Middle );
		Input.bRightDown = ImGui::IsMouseDown( ImGuiMouseButton_Right );
		Input.bLeftClicked = ImGui::IsMouseClicked( ImGuiMouseButton_Left );
		Input.bMiddleClicked = ImGui::IsMouseClicked( ImGuiMouseButton_Middle );
		Input.bRightClicked = ImGui::IsMouseClicked( ImGuiMouseButton_Right );
		Input.bCtrl = IO.KeyCtrl;
		Input.bShift = IO.KeyShift;
		Input.bAlt = IO.KeyAlt;
		Input.bEscapePressed = ImGui::IsKeyPressed( ImGuiKey_Escape, false );
		const auto Key = [&]( ImGuiKey K ) { return ImGui::IsKeyDown( K ) ? 1.0f : 0.0f; };
		Input.Fly = FVector3( Key( ImGuiKey_D ) - Key( ImGuiKey_A ), Key( ImGuiKey_E ) - Key( ImGuiKey_Q ), Key( ImGuiKey_W ) - Key( ImGuiKey_S ) );
		Input.DeltaTime = IO.DeltaTime;
		Input.bHovered = bHovered;
		return Input;
	}

	// 表示中の最前面だけを調べる。ドラッグ中は対象スロットを示し、離したときに一度だけ文書を変更する。
	void HandleMaterialDrop( FState& S, const FEditorRay& Ray, const FString& Path, bool bDelivery )
	{
		using NEditorCulture::Text;
		FEditorPickOptions Options; // 当たり判定の箱、目印、無効な物体には割り当てない。
		Options.bPickDisabled = false;
		Options.bPickMaterial = true;
		const auto Hits = NWorldEditor::PickObjects( S.Session.Document.Get(), Ray, NWorldEditorUI::MakeShapeContext( S ), Options ); // 手前の表示面から並んだ候補。
		if ( Hits.IsEmpty() || Hits[0].MaterialIndex < 0 )
		{
			if ( bDelivery )
			{
				NWorldEditorUI::SetStatus( S, Text( "メッシュの面を指定してください", "Drop onto a mesh surface" ), true );
			}
			return;
		}
		const auto& Hit = Hits[0]; // 表示面のうち最も手前の一つ。非表示の物体は形状の列挙時に省かれる。
		const int32 Slot = ImGui::GetIO().KeyShift ? INDEX_NONE : Hit.MaterialIndex; // Shift は同じ部品の全スロット。
		const FString Label = Slot == INDEX_NONE ? FString( Text( "全スロット", "All slots" ) ) : FString::Printf( Text( "スロット %d", "Slot %d" ), Slot ); // 適用範囲を確定前に示す。
		const bool bModel = Hit.Surface == FEditorShape::ESurface::Model; // 同じ配置に両部品がある場合も交差した側を使う。
		const int32 Count = bDelivery ? NWorldEditorUI::ApplyViewportMaterial( S, Hit.ObjectId, Slot, Path, bModel ) : NWorldEditorUI::CountViewportMaterialTargets( S, Hit.ObjectId, Slot, bModel ); // ドラッグ中は書き込まない。
		if ( bDelivery && ( Count == 0 || S.bStatusIsError ) )
		{
			return;
		}
		const int32 Total = NWorldEditorUI::GetMaterialSelectionSize( S, Hit.ObjectId, true ); // 選択部品または配置の総数。
		const FString Range = Total > 1 || Count == 0 ? FString::Printf( Text( "  対象 %d / %d", "  Targets %d / %d" ), Count, Total ) : FString(); // 適用できない配置を確定前に数から除く。
		const FString Name = NWorldEditor::GetAssetDisplayName( Path ) + "  " + Label + Range; // マテリアルと適用範囲。
		if ( !bDelivery )
		{
			S.bHasDropPreview = true;
			S.DropPreviewPosition = Ray.Origin + Ray.Direction * Hit.Distance;
			S.DropPreviewName = Name;
			return;
		}
		NWorldEditorUI::SetStatus( S, Name );
	}

	void HandleDrop( FState& S, const ImVec2& Origin )
	{
		S.bHasDropPreview = false;
		if ( !ImGui::BeginDragDropTarget() )
		{
			return;
		}
		const ImGuiPayload* Source = ImGui::GetDragDropPayload(); // ファイルと配置パネルで同じ位置計算を使う。
		const bool bActor = Source && Source->IsDataType( NWorldEditorUI::PlacementPayloadType ); // 種類を表す英語名はパスとして解釈しない。
		const ImGuiPayload* Payload = ImGui::AcceptDragDropPayload( bActor ? NWorldEditorUI::PlacementPayloadType : NWorldEditorUI::AssetPayloadType, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect | ImGuiDragDropFlags_AcceptNoPreviewTooltip );
		if ( Payload && Payload->Data && Payload->DataSize > 1 && static_cast<const char*>( Payload->Data )[Payload->DataSize - 1] == 0 )
		{
			const FString Path( static_cast<const char*>( Payload->Data ), Payload->DataSize - 1 ); // ドラッグ元が指定した長さの範囲で読む。
			const ImVec2 Mouse = ImGui::GetIO().MousePos;
			const FEditorRay Ray = S.Session.Camera.ScreenToRay( S.View, Mouse.x - Origin.x, Mouse.y - Origin.y );
			if ( !bActor && !Path.IsEmpty() && NWorld::IsValidMaterialAssetPath( Path ) )
			{
				HandleMaterialDrop( S, Ray, Path, Payload->IsDelivery() );
				ImGui::EndDragDropTarget();
				return;
			}
			FEditorPlacementOptions Options;
			if ( S.Session.bSnap )
			{
				Options.SnapStep = S.Session.MoveSnap;
			}
			const FEditorPlacement Placement = NWorldEditor::ComputePlacement( Ray, &S.Session.Document.Get(), NWorldEditorUI::MakeShapeContext( S ), Options );
			S.bHasDropPreview = true;
			S.DropPreviewPosition = Placement.Position;
			S.DropPreviewName = bActor ? FString( NWorldEditorUI::GetPlacementLabel( Path ) ) : NWorldEditor::GetAssetDisplayName( Path );
			if ( Payload->IsDelivery() )
			{
				const bool bPlaced = bActor ? NWorldEditorUI::PlaceActor( S, Path, Placement.Position ) : S.Session.CreateAsset( Path, Placement.Position, S.AssetInfo.Get() ) != WorldNoId; // 一度のドロップで一回だけ履歴を進める。
				if ( !bPlaced )
				{
					NWorldEditorUI::SetStatus( S, NEditorCulture::Text( "配置できません：", "Cannot place " ) + Path, true );
				}
				S.bHasDropPreview = false;
			}
		}
		ImGui::EndDragDropTarget();
	}
}

void NWorldEditorUI::RecordWorldScene( FWorldEditorState& S, FDrawContext& Draw )
{
	// ビューポートを経由しない記録でも、親の移動を含めた最新の姿勢を使う。
	S.FrameTransforms = NWorld::ComputeAllWorldTransforms( S.Session.Document.Get() );
	const auto& Camera = S.Session.Camera; // 中間画像を使わない経路でも選択と同じ投影を使う。
	FCamera View = FCamera::MakePerspective( Camera.GetEye(), Camera.Target, S.View.FovY ); // 編集中の視点。
	View.Near = S.View.Near;
	View.Far = S.View.Far;
	const FMaterialSceneState Scene = NWorld::MakeSurfaceScene( S.Session.Document.Get().Settings.Environment, View, static_cast<int32>( S.ViewSize.x ), static_cast<int32>( S.ViewSize.y ), ImGui::GetCurrentContext() ? static_cast<float32>( ImGui::GetTime() ) : 0.0f ); // 画面なしの記録では時刻を固定。
	RecordScene( Draw, S, false, Scene );
}

void NWorldEditorUI::DrawViewport( FWorldEditorState& S )
{
	PROFILE_SCOPE_OWNER( NProfileCategory::Debug, "WorldEditor", "Viewport" );
	const ImVec2 Origin = ImGui::GetCursorScreenPos();
	ImVec2 Size = ImGui::GetContentRegionAvail();
	Size.y -= ImGui::GetFrameHeightWithSpacing() + 4.0f;   // 下の状態表示のぶん
	if ( Size.x < 64.0f || Size.y < 64.0f )
	{
		S.ViewOrigin = Origin;
		S.ViewSize = ImVec2( 0.0f, 0.0f );
		return;
	}
	Size.x = NMath::Floor( Size.x );
	Size.y = NMath::Floor( Size.y );
	S.ViewOrigin = Origin;
	S.ViewSize = Size;
	S.View.Width = static_cast<int32>( Size.x );
	S.View.Height = static_cast<int32>( Size.y );

	EnsureScreen( S, S.View.Width, S.View.Height );
	const FEditorCamera& Camera = S.Session.Camera; // 編集用の投影は選択したレンズから独立させる。
	S.View.Near = NMath::Max( Camera.Distance * 0.01f, 0.01f );
	S.View.Far = NMath::Max( Camera.Distance * 300.0f, 500.0f );
	FCamera ViewCamera = FCamera::MakePerspective( Camera.GetEye(), Camera.Target, S.View.FovY ); // ギズモや選択と共通の視点。
	ViewCamera.Near = S.View.Near;
	ViewCamera.Far = S.View.Far;
	const uint32 ViewRevision = S.Session.Document.GetRevision(); // 主画面を描いた後にもドロップや操作で配置が変わり得る。
	RenderScene( S, ViewCamera, nullptr, 0 );

	ImDrawList* DrawList = ImGui::GetWindowDrawList();
	if ( S.ViewTarget.IsValid() )
	{
		const auto& Display = S.bShowPostTarget ? S.PostTarget : S.ViewTarget; // 後処理が無効なときも同じ背景と格子を使う。
		DrawList->AddImage( NDebugUI::GetImGuiTexture( Display->GetImageHandle().Value ), Origin, ImVec2( Origin.x + static_cast<float32>( S.ViewWidth ), Origin.y + static_cast<float32>( S.ViewHeight ) ) );
	}

	// 画像の上に重ねた操作欄へ押下やドロップを行っても、背後のワールドへ入力を渡さない。
	const float32 ToolbarHeight = NMath::Min( Size.y - 1.0f, ImGui::GetFontSize() * 1.5f + 6.0f ); // 射影とマウス座標は元の画像全体を基準にする。
	ImGui::SetCursorScreenPos( ImVec2( Origin.x, Origin.y + ToolbarHeight ) );
	ImGui::InvisibleButton( "##WorldView", ImVec2( Size.x, Size.y - ToolbarHeight ), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight );
	// プレビューの描画と入力の除外に同じ範囲を使う。
	const float32 Width = Size.x >= 260 && Size.y >= 170 ? NMath::Min( 384.0f, NMath::Min( Size.x * 0.32f, Size.y * 0.36f * S.CameraAspect ) ) : 0.0f; // ウィンドウや他のパネルをはみ出さない。
	const ImVec2 End( Origin.x + Size.x - 12, Origin.y + Size.y - 12 ); // 右下に寄せる。
	const ImVec2 Start( End.x - Width, End.y - Width / S.CameraAspect ); // 縦画角を保つ。
	const float32 Line = ImGui::GetTextLineHeight() + 6.0f; // 名前の高さ。

	const auto* Selected = S.Session.Document.Get().FindObject( S.Session.GetPrimary() ); // 他のアクターの選択中は全面で編集できる。
	const bool bOverPreview = Width > 0 && Selected && Selected->Camera.IsSet() && Selected->Camera->IsValid() && !S.HiddenInEditor.Contains( Selected->Id ) && ImGui::IsMouseHoveringRect( ImVec2( Start.x - 2, Start.y - Line ), ImVec2( End.x + 2, End.y + 2 ) ); // 確認画像越しに物体を動かさない。
	const bool bHovered = !bOverPreview && ImGui::IsItemHovered();
	if ( bOverPreview )
	{
		S.bHasDropPreview = false;
	}
	else
	{
		HandleDrop( S, Origin );
	}
	if ( bHovered && ImGui::IsWindowFocused( ImGuiFocusedFlags_RootAndChildWindows ) )
	{
		S.bAnyPanelFocused = true;
	}
	NDebugUI::ProcessWorldEditorInput( S, CaptureInput( S, Origin, bHovered ) );
	DrawOverlay( S, DrawList, Origin, Size );
	DrawCameraPreview( S, DrawList, Start, End, Line, ViewRevision );
}

void NWorldEditorUI::ReleaseViewport( FWorldEditorState& S )
{
	S.CameraCapture = {};
	S.ViewCapture = {};
	S.ViewTarget.Reset();
	S.PostTarget.Reset();
	S.PostMaterial.Reset();
	S.CameraPreview.Reset();
	S.CameraPost.Reset();
	S.CameraColor.Reset();
	S.bShowCameraPost = false;
	S.bShowPostTarget = false;
	S.ViewWidth = 0;
	S.ViewHeight = 0;
}

void NDebugUI::ProcessWorldEditorInput( FWorldEditorState& S, const FWorldEditorInput& Input )
{
	using EMouseMode = FState::EMouseMode;
	CWorldEditorSession& Session = S.Session;
	FEditorCamera& Camera = Session.Camera;
	const FEditorRay Ray = Camera.ScreenToRay( S.View, Input.MouseX, Input.MouseY );
	S.bViewHovered = Input.bHovered;

	if ( Input.bHovered && Input.Wheel != 0.0f && S.MouseMode == EMouseMode::None )
	{
		Camera.Zoom( Input.Wheel );
	}

	switch ( S.MouseMode )
	{
	case EMouseMode::None:
	{
		if ( !Input.bHovered )
		{
			S.HoverHandle = EEditorGizmoHandle::None;
			S.HoverObjectId = WorldNoId;
			break;
		}
		UpdateHover( S, Ray, Input );
		if ( Input.bRightClicked )
		{
			S.MouseMode = EMouseMode::Look;
		}
		else if ( Input.bMiddleClicked )
		{
			S.MouseMode = EMouseMode::Pan;
		}
		else if ( Input.bLeftClicked )
		{
			if ( Input.bAlt )
			{
				S.MouseMode = EMouseMode::Orbit;
			}
			else if ( S.HoverHandle != EEditorGizmoHandle::None && Session.BeginGizmoDrag( S.View, S.HoverHandle, Ray ) )
			{
				S.MouseMode = EMouseMode::Gizmo;
			}
			else
			{
				S.MouseMode = EMouseMode::Pending;
				S.PressPosition = ImVec2( Input.MouseX, Input.MouseY );
			}
		}
		break;
	}
	case EMouseMode::Orbit:
		if ( Input.bLeftDown )
		{
			Camera.Orbit( Input.MouseDeltaX, Input.MouseDeltaY );
		}
		else
		{
			S.MouseMode = EMouseMode::None;
		}
		break;
	case EMouseMode::Pan:
		if ( Input.bMiddleDown )
		{
			Camera.Pan( S.View, Input.MouseDeltaX, Input.MouseDeltaY );
		}
		else
		{
			S.MouseMode = EMouseMode::None;
		}
		break;
	case EMouseMode::Look:
		if ( Input.bRightDown )
		{
			Camera.LookAround( Input.MouseDeltaX, Input.MouseDeltaY );
			// 飛ぶ: 右・上・前。Shift で速く
			Camera.MoveLocal( Input.Fly * ( Camera.Distance * 0.8f * ( Input.bShift ? 3.0f : 1.0f ) * Input.DeltaTime ) );
		}
		else
		{
			S.MouseMode = EMouseMode::None;
		}
		break;
	case EMouseMode::Gizmo:
		if ( !Session.IsGizmoDragging() )
		{
			S.MouseMode = EMouseMode::None;   // 外から取り消された（Esc のショートカットなど）
		}
		else if ( Input.bEscapePressed || Input.bRightClicked || !CanUseGizmo( S ) )
		{
			Session.CancelGizmoDrag();
			S.MouseMode = EMouseMode::None;
		}
		else if ( Input.bLeftDown )
		{
			Session.UpdateGizmoDrag( Ray, Input.bCtrl );
		}
		else
		{
			Session.EndGizmoDrag();
			S.MouseMode = EMouseMode::None;
		}
		break;
	case EMouseMode::Pending:
	{
		const float32 Moved = NMath::Max( NMath::Abs( Input.MouseX - S.PressPosition.x ), NMath::Abs( Input.MouseY - S.PressPosition.y ) );
		if ( !Input.bLeftDown )
		{
			// クリック: 同じものを続けて押すと、重なった次のもの。編集メッシュの編集中は、メッシュの要素を選ぶ
			const CWorldEditorSession::ESelectMode Mode = GetSelectMode( Input );
			if ( Session.IsMeshEditing() )
			{
				Session.MeshClickSelect( S.View, S.PressPosition.x, S.PressPosition.y, Mode );
			}
			else
			{
				const FEditorRay PressRay = Camera.ScreenToRay( S.View, S.PressPosition.x, S.PressPosition.y );
				Session.ClickSelect( PressRay, NWorldEditorUI::MakeShapeContext( S ), Mode, Mode == CWorldEditorSession::ESelectMode::Replace );
				if ( S.PinnedObject == WorldNoId )
				{
					S.InspectorComponents.Reset();
				}
			}
			S.MouseMode = EMouseMode::None;
		}
		else if ( Moved > DragThreshold )
		{
			S.MouseMode = EMouseMode::Marquee;
		}
		break;
	}
	case EMouseMode::Marquee:
		if ( !Input.bLeftDown )
		{
			if ( Session.IsMeshEditing() )
			{
				Session.MeshRectSelect( S.View, S.PressPosition.x, S.PressPosition.y, Input.MouseX, Input.MouseY, GetSelectMode( Input ), !Input.bAlt );
			}
			else
			{
				Session.RectSelect( NWorldEditorUI::MakeShapeContext( S ), S.PressPosition.x, S.PressPosition.y, Input.MouseX, Input.MouseY, GetSelectMode( Input ) );
				if ( S.PinnedObject == WorldNoId )
				{
					S.InspectorComponents.Reset();
				}
			}
			S.MouseMode = EMouseMode::None;
		}
		break;
	}
}
