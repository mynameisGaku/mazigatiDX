// SPDX-License-Identifier: MIT
#include "Library/Framework/Render/Scene/Model/Passes/ModelScenePassSubsystem.h"
#include "StaticModelSceneView.h"

#include "Library/Core/Log/Log.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Model/Model.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Material/Material.h"
#include "Library/Framework/Material/MaterialSubsystem.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Draw/DrawScopes.h"
#include "Library/Framework/Render/Graph/RenderGraphBuilder.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneSurfaceInputs.h"
#include "Library/Framework/Render/LightCulling/TileLightListStats.h"
#include "Library/Framework/Scene/Scene.h"

namespace
{
	// 左の模型。シーンの通常のゲームオブジェクト描画から一個体を記録する。
	class CStaticModelSceneObject final : public CGameObject
	{
	public:
		// シーンが所有するビューを参照し、モデルの個体を生存させる。
		CStaticModelSceneObject( const CStaticModelSceneView& InView, const TSharedPtr<CModelInstance>& InModel ) : View( InView ), Model( InModel ) {}
		// 現在のワールド変換で模型を描く。
		void Draw( FDrawContext& Output ) override
		{
			if ( const auto* Transform = GetComponent<CTransformComponent>() )
			{
				View.RecordModel( Output, Model->GetHandle(), Transform->GetWorldTransform().ToMatrix() );
			}
		}

	private:
		const CStaticModelSceneView& View; // 所属するシーンのカメラと照明。
		TSharedPtr<CModelInstance> Model; // このオブジェクトが描く模型。
	};

	// 描画する個体と配置をゲームオブジェクトに保持させる。
	void PlaceSceneModel( CScene& Scene, const CStaticModelSceneView& View, const TSharedPtr<CModelInstance>& Model, const FTransform& Pose )
	{
		Scene.SpawnObject<CStaticModelSceneObject>( View, Model )->AddComponent<CTransformComponent>()->SetLocalTransform( Pose );
	}

	// 右の模型。並列の描画システムが、エンティティのワールド変換と一緒に読む。
	struct FStaticModelPlacement
	{
		TSharedPtr<CModelInstance> Model; // 元形状を左の模型と共有する別の個体。
	};
	// カメラに正対する板へシェーダーを適用する。材質や形状の記録に失敗したら false。
	bool RecordMaterialCard( FDrawContext& Draw, CMaterial& Material, const FMaterialSceneState& Scene, float32 Depth )
	{
		const FVector3 Normal( 0.0f, 0.0f, -1.0f ); // カメラ側を向いた板。
		const FShaderVertex3D Vertices[] = {
			FShaderVertex3D::Make( FVector3( -1.35f, -0.50f, 0.0f ), Normal, FColor32::White, 0.0f, 1.0f ),
			FShaderVertex3D::Make( FVector3( -1.35f, 0.50f, 0.0f ), Normal, FColor32::White, 0.0f, 0.0f ),
			FShaderVertex3D::Make( FVector3( 1.35f, 0.50f, 0.0f ), Normal, FColor32::White, 1.0f, 0.0f ),
			FShaderVertex3D::Make( FVector3( 1.35f, -0.50f, 0.0f ), Normal, FColor32::White, 1.0f, 1.0f )
		}; // 小さい不透明板の左右からはみ出すように置き、同じ板で遮蔽と表示を比較する。
		const uint16 Indices[] = { 0, 1, 2, 0, 2, 3 }; // 一枚の四角形。
		const FMatrix4x4 World = FMatrix4x4::Translate( FVector3( 0.0f, 0.0f, Depth ) ); // 既存モデルの前後を切り替える。
		if ( !Material.BeginSurface( Draw, Scene ) )
		{
			return false;
		}
		const bool bRecorded = Material.DrawSurfaceMesh( Draw, Vertices, 4, Indices, 6, World, FColor32::White ); // この材質のシェーダーで直接 HDR へ描く。
		Material.EndSurface( Draw );
		return bRecorded;
	}
}

bool CStaticModelSceneView::Open( CScene& GameScene, ESceneRenderPath InPath, const FString& Transparency, TOptional<int32> LightCount, bool bInShowTimings, const FString& ForwardPosition, const FString& RefractionPosition, const FString& SurfaceKind, const FString& GraphMode, FString& OutError )
{
	SetupGraph = {};
	PostView = {};
	bDepthPrepass = GraphMode == "depth" || GraphMode == "depth-direct";
	if ( !GraphMode.IsEmpty() && GraphMode != "depth-direct" )
	{
		ModelSceneGraphSetup& Setup = GraphMode == "insert" || GraphMode == "temporary" ? PostView : SetupGraph; // 追加だけなら描画の最後に登録する。
		Setup = [GraphMode]( CRenderGraphBuilder& Graph, const FModelSceneGraphInputs& Images )
		{
			if ( GraphMode == "depth" )
			{
				return Graph.SortByDependencies();
			}
			if ( GraphMode == "standard" )
			{
				return true;
			}
			// replace の置換はシーン側が半透明の段階で行う。ここでは合成後に確認用の画像を加える。
			const bool bTiled = GraphMode == "temporary"; // 左右の縮小画像を同じ一時描画先で順に作る。
			CAssetSubsystem* Assets = bTiled ? GetAppSubsystem<CAssetSubsystem>() : nullptr; // 描画先の登録窓口を借りる。
			IAssetBackend* Backend = Assets ? Assets->GetBackend() : nullptr; // 記録した命令が使い終わるまで生存する。
			if ( bTiled && !Backend )
			{
				return false;
			}
			const int32 Width = bTiled ? 128 : 256; // 一度に表示する範囲の幅。
			for ( int32 X = 0; X < 256; X += Width )
			{
				FImageHandle Preview = Images.Color; // 通常は元の HDR 画像を直接読む。
				if ( bTiled )
				{
					FRenderTargetDesc Desc{ Width, 144, false, false }; // 片側だけの面積で済ませる。
					Preview = Graph.CreateDrawTarget( *Backend, Desc );
					if ( !Preview.IsValid() )
					{
						return false;
					}
					FRenderGraphDrawPassDesc Resize; // 描画先の外に出た半分は切り取られる。
					Resize.Name = X == 0 ? "StaticModel.Downsample" : "StaticModel.DownsampleRight";
					Resize.Reads.Add( Images.Color );
					Resize.Writes.Add( Preview );
					if ( !Graph.AddPass( Resize, [Preview, X, Color = Images.Color]( FDrawContext& Draw )
					{
						if ( !Draw.PushTarget( Preview ) )
						{
							return false;
						}
						Draw.Blend( EDrawBlend::Opaque );
						Draw.ImageStretch( -static_cast<float>( X ), 0.0f, 256.0f - X, 144.0f, Color );
						Draw.PopTarget();
						return true;
					} ) )
					{
						return false;
					}
				}
				FRenderGraphDrawPassDesc Pass; // 表示が終わった側の作業領域を次の縮小に返す。
				Pass.Name = X == 0 ? "StaticModel.Preview" : "StaticModel.PreviewRight";
				Pass.Reads.Add( Preview );
				if ( !Graph.AddPass( Pass, [Preview, X, Width]( FDrawContext& Draw )
				{
					Draw.Blend( EDrawBlend::Opaque );
					if ( X == 0 )
					{
						Draw.Box( 32, 192, 304, 352, FColor32( 24, 220, 172 ) );
					}
					Draw.ImageStretch( 40.0f + X, 200.0f, 40.0f + X + Width, 344.0f, Preview );
					return true;
				} ) )
				{
					return false;
				}
				if ( bTiled && !Graph.EndLifetime( Preview ) )
				{
					return false;
				}
			}
			return !bTiled || Graph.GetReuseCount() > 0;
		};
	}
	Path = InPath;
	bShowTimings = bInShowTimings;
	bCompareLights = LightCount.IsSet();
	Lights.Reset();
	LightListText.Reset();
	TimingText.Reset();
	bReportedReady = false;
	DrawError.Reset();
	Ambient = FColor( 0.12f, 0.12f, 0.12f );
	const bool bReady = Transparency.IsEmpty() ? AddPyramids( GameScene, OutError ) : AddTransparencyCards( GameScene, Transparency, OutError ); // 資源と配置が揃った時だけビューを差し替える。
	if ( !bReady )
	{
		return false;
	}
	if ( bCompareLights )
	{
		PrepareComparisonLights( LightCount.GetValue() );
	}
	ForwardOpaqueMaterial.Reset();
	ForwardOpaque = {};
	if ( !ForwardPosition.IsEmpty() )
	{
		CMaterialSubsystem* Materials = GetAppSubsystem<CMaterialSubsystem>(); // 既存の材質ライブラリから錆を読み込む。
		ForwardOpaqueMaterial = Materials ? Materials->LoadMaterial( "Engine:/Materials/Surface/RustedMetal.gxmaterial" ) : nullptr;
		if ( !ForwardOpaqueMaterial || !ForwardOpaqueMaterial->PrepareShaders() )
		{
			OutError = "Could not prepare RustedMetal for the forward-only opaque pass.";
			ForwardOpaqueMaterial.Reset();
			return false;
		}
		ForwardMaterialDepth = ForwardPosition == "front" ? -0.5f : 0.5f;
		ForwardOpaque = [this]( FDrawContext& Draw, const FCamera& InCamera, const FCameraViewport& Viewport ) { return RecordForwardMaterial( Draw, InCamera, Viewport ); };
	}
	if ( !PrepareRefraction( GameScene, RefractionPosition, OutError ) )
	{
		return false;
	}
	if ( !SurfaceKind.IsEmpty() && !AddStandardSurface( GameScene, SurfaceKind, OutError ) )
	{
		return false;
	}
	GameScene.SetSceneViewPass( [this]( TArrayView<const FDrawSpan> Spans, FDrawContext& Output, FSceneViewContext* ViewContext )
	{
		// モデルがないときは描画先を準備せず、シーン共通の処理だけを通す。
		if ( Spans.IsEmpty() )
		{
			return false;
		}
		FString Reason; // 今のフレームで通常の描画へ戻る理由。
		if ( !RecordView( Spans, Output, Reason, ViewContext ) )
		{
			if ( Reason != DrawError )
			{
				LOG( LogTemp, Error, "StaticModel: model scene path '%s' failed: %s", NSceneRenderPath::GetName( Path ), *Reason );
			}
			DrawError = MoveTemp( Reason );
			bReportedReady = false;
			return false;
		}
		if ( !bReportedReady )
		{
			LOG( LogTemp, Log, "StaticModel: prepared model scene path '%s' with %d placements from %d object/system spans and %d local lights", NSceneRenderPath::GetName( Path ), View.GetNumModels(), Spans.Num(), Lights.Num() );
			if ( ForwardOpaque )
			{
				LOG( LogTemp, Log, "StaticModel: forward-only opaque pass recorded RustedMetal at z=%g", static_cast<double>( ForwardMaterialDepth ) );
			}
			if ( View.GetRenderer().HasDepthPrepass() )
			{
				LOG( LogTemp, Log, "StaticModel: model depth prepass enabled" );
			}
			if ( !MaterialBindings.IsEmpty() )
			{
				LOG( LogTemp, Log, "StaticModel: recorded %d bound model material surfaces", View.GetNumBoundSurfaces() );
			}
			if ( !Surfaces.IsEmpty() )
			{
				LOG( LogTemp, Log, "StaticModel: model scene recorded %d refractive Substrate surfaces", Surfaces.Num() );
			}
			bReportedReady = true;
		}
		DrawError.Reset();
		return true;
	} );
	OutError.Reset();
	return true;
}

bool CStaticModelSceneView::AddPyramids( CScene& GameScene, FString& OutError )
{
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>(); // 元モデルを読み込む窓口。
	const TSharedPtr<CModel> Source = Assets ? Assets->LoadModel( "StaticModel/Pyramid.obj" ) : nullptr; // 左右で共有する元形状。
	const TSharedPtr<CModelInstance> Left = Source ? Source->CreateInstance() : nullptr; // 通常オブジェクト側の個体。
	const TSharedPtr<CModelInstance> Right = Source ? Source->CreateInstance() : nullptr; // ECS 側の個体。
	if ( !Left || !Right )
	{
		OutError = "Could not create two model instances from StaticModel/Pyramid.obj.";
		return false;
	}
	Camera = FCamera::MakePerspective( FVector3( 1.0f, 3.0f, -7.0f ), FVector3( 0.0f, 0.9f, 0.0f ) );
	Camera.Near = 0.1f;
	Camera.Far = 30.0f;
	FLight Warm = FLight::MakePoint( FVector3( -1.8f, 2.4f, -2.0f ), 4.2f, FColor( 2.5f, 0.58f, 0.12f ) ); // 左の金色の面を照らす。
	Warm.QuadraticAttenuation = 0.20f;
	const FVector3 SpotPosition( 1.5f, 2.5f, -2.5f ); // 模型とカメラの間に置く。
	const FVector3 SpotTarget( 1.5f, 0.9f, 0.0f ); // 青い斜面の中心を狙う。
	FLight Cool = FLight::MakeSpot( SpotPosition, SpotTarget - SpotPosition, 1.6f, 1.05f, 5.5f, FColor( 0.12f, 0.65f, 2.5f ) ); // 右の青い面に合わせたスポットライト。
	Cool.QuadraticAttenuation = 0.18f;
	Lights.Add( Warm );
	Lights.Add( Cool );

	const FTransform LeftPose( FVector3( -1.5f, 0.0f, 0.0f ), FQuaternion::FromAxisAngle( FVector3::Up, 1.95f ) ); // 金色の面をカメラへ向ける。
	GameScene.SpawnObject<CStaticModelSceneObject>( *this, Left )->AddComponent<CTransformComponent>()->SetLocalTransform( LeftPose );
	const FTransform RightPose( FVector3( 1.5f, 0.0f, 0.0f ), FQuaternion::FromAxisAngle( FVector3::Up, -0.79f ) ); // 青い面をカメラへ向ける。
	GameScene.SpawnEntityTransform( RightPose, FStaticModelPlacement { Right } );
	GameScene.AddDrawSystem( "StaticModel.Draw", [this]( FDrawContext& Draw, const FTransformView& Transform, const FStaticModelPlacement& Placement )
	{
		RecordModel( Draw, Placement.Model->GetHandle(), Transform.GetWorldMatrix() );
	} );
	return true;
}

bool CStaticModelSceneView::AddTransparencyCards( CScene& GameScene, const FString& Layout, FString& OutError )
{
	Camera = FCamera::MakePerspective( FVector3( 0.0f, 0.0f, -6.0f ), FVector3::Zero );
	Camera.Near = 0.1f;
	Camera.Far = 30.0f;
	// 混在材質の配置は環境光だけで照らし、各画素の合成色を材質値から直接比較できるようにする。
	if ( Layout == "mixed-glass" || Layout == "mixed-glass-reversed" || Layout == "mixed-glass-fade" || Layout == "mixed-glass-zero" )
	{
		Ambient = FColor( 1.0f, 1.0f, 1.0f );
		return AddMaterialGlass( GameScene, Layout, OutError );
	}
	Ambient = FColor( 0.50f, 0.50f, 0.50f );
	Lights.Add( FLight::MakePoint( FVector3( -1.6f, 1.3f, -3.0f ), 6.0f, FColor( 0.30f, 0.22f, 0.16f ) ) );
	const FVector3 SpotPosition( 1.4f, 0.8f, -3.0f ); // 二枚の板にかかる局所光。
	Lights.Add( FLight::MakeSpot( SpotPosition, -SpotPosition, 1.25f, 0.7f, 6.0f, FColor( 0.16f, 0.22f, 0.30f ) ) );
	if ( Layout == "cutout" || Layout == "cutout-front" || Layout == "cutout-back" || Layout == "cutout-wall" || Layout == "cutout-fade" )
	{
		return AddCutoutCards( GameScene, Layout, OutError );
	}
	const bool bRefraction = Layout == "refraction" || Layout == "refraction-opaque"; // 背景を読むガラスの検証では、二枚より奥に不透明な色を置く。
	const bool bLayers = Layout == "layers" || Layout == "reversed"; // 同じ二枚を登録順だけ入れ替えて比較する。
	const bool bCoplanar = Layout == "coplanar" || Layout == "gold-coplanar"; // 不透明な面と同じ奥行きを比べる。
	const bool bReference = Layout == "gold" || Layout == "blue" || Layout == "gold-coplanar"; // 各層の元の色を、合成前の照明で表示する。
	if ( !bRefraction && !bLayers && !bCoplanar && !bReference && Layout != "opaque" && Layout != "front" && Layout != "behind" && Layout != "zero" )
	{
		OutError = "Unknown transparency layout. Use opaque, front, behind, layers, reversed, zero, gold, blue, coplanar, gold-coplanar, cutout, cutout-front, cutout-back, cutout-wall, cutout-fade, mixed-glass, mixed-glass-reversed, mixed-glass-fade, mixed-glass-zero, refraction or refraction-opaque.";
		return false;
	}
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>(); // 板の元形状を一度読み込む。
	const auto Source = Assets ? Assets->LoadModel( "StaticModel/TwoToneCard.obj" ) : nullptr; // 三枚とも同じ二色の板を使う。
	const auto Backing = Source ? Source->CreateInstance() : nullptr; // 奥行きを書く小さい板。
	const auto Gold = Source ? Source->CreateInstance() : nullptr; // 左半分が金色の板。
	const auto Blue = Source ? Source->CreateInstance() : nullptr; // 半回転させて左半分を青にした板。
	const float32 Opacity = bReference ? 1.0f : 0.5f; // 元の色を示す場合以外は半透明で合成する。
	if ( !Backing || !Gold || !Blue || !Gold->GetAppearance().SetOpacity( Layout == "zero" ? 0.0f : Opacity ) || !Blue->GetAppearance().SetOpacity( Opacity ) )
	{
		OutError = "Could not prepare StaticModel/TwoToneCard.obj and its instance opacities.";
		return false;
	}
	// 通常のゲームオブジェクトとして一枚ずつ登録し、透明な二枚を別々の描画範囲に置く。
	const auto Place = [&]( const TSharedPtr<CModelInstance>& Model, float32 Depth, float32 Size, float32 Rotation )
	{
		const FTransform Pose( FVector3( 0.0f, 0.0f, Depth ), FQuaternion::FromAxisAngle( FVector3::Forward, Rotation ), FVector3( Size, Size, Size ) ); // カメラの前に板を正対させる。
		PlaceSceneModel( GameScene, *this, Model, Pose );
	};
	if ( bRefraction )
	{
		const auto Wall = Source->CreateInstance(); // 通常の半透明と特殊ガラスを通して見える二色の壁。
		if ( !Wall )
		{
			OutError = "Could not create the opaque background for refraction.";
			return false;
		}
		Place( Wall, 2.4f, 3.8f, NMath::PI );
	}
	if ( !bReference )
	{
		Place( Backing, 0.0f, 0.8f, NMath::PI * 0.5f );
	}
	if ( Layout == "reversed" )
	{
		Place( Blue, -0.5f, 1.8f, NMath::PI );
	}
	if ( Layout != "opaque" && Layout != "refraction-opaque" && Layout != "blue" )
	{
		const float32 Depth = Layout == "behind" ? 1.0f : -1.0f; // 小さい板の奥か手前に置く。
		Place( Gold, bCoplanar ? 0.0f : Depth, 1.8f, 0.0f );
	}
	if ( Layout == "layers" || Layout == "blue" )
	{
		Place( Blue, -0.5f, 1.8f, NMath::PI );
	}
	return true;
}

bool CStaticModelSceneView::AddCutoutCards( CScene& GameScene, const FString& Layout, FString& OutError )
{
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>(); // 完全な画像と参照画像で同じ材質を使う。
	const auto Grate = Assets ? Assets->LoadModel( "StaticModel/Cutout/Grate.obj" ) : nullptr; // 左端は無地、残りは穴のある材質。
	const auto Card = Assets ? Assets->LoadModel( "StaticModel/TwoToneCard.obj" ) : nullptr; // 格子越しに見える壁とガラス。
	const auto Front = Grate ? Grate->CreateInstance() : nullptr; // 最前面に置き、通過画素だけが奥を隠す。
	const auto Wall = Card ? Card->CreateInstance() : nullptr; // 背景全体を覆う不透明な壁。
	const auto Glass = Card ? Card->CreateInstance() : nullptr; // 右半分で壁と格子の間に置く。
	if ( !Front || !Wall || !Glass || !Glass->GetAppearance().SetOpacity( 0.5f ) || ( Layout == "cutout-fade" && !Front->GetAppearance().SetOpacity( 0.5f ) ) )
	{
		OutError = "Could not prepare the cutout grate, wall and glass.";
		return false;
	}
	if ( Layout == "cutout" || Layout == "cutout-front" || Layout == "cutout-fade" )
	{
		PlaceSceneModel( GameScene, *this, Front, FTransform( FVector3( 0.0f, 0.0f, -1.0f ), FQuaternion::Identity ) );
	}
	if ( Layout != "cutout-front" )
	{
		PlaceSceneModel( GameScene, *this, Wall, FTransform( FVector3( 0.0f, 0.0f, 1.0f ), FQuaternion::Identity, FVector3( 2.8f, 2.8f, 1.0f ) ) );
		if ( Layout != "cutout-wall" )
		{
			PlaceSceneModel( GameScene, *this, Glass, FTransform( FVector3( 1.2f, 0.0f, 0.0f ), FQuaternion::FromAxisAngle( FVector3::Forward, NMath::PI ), FVector3( 1.2f, 1.6f, 1.0f ) ) );
		}
	}
	return true;
}

bool CStaticModelSceneView::AddMaterialGlass( CScene& GameScene, const FString& Layout, FString& OutError )
{
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>(); // 二つのモデルを同じビューの資源から準備する。
	const auto PanelAsset = Assets ? Assets->LoadModel( "StaticModel/Cutout/LayeredPanel.obj" ) : nullptr; // 銅、格子と前後二枚のガラスを持つ一個体。
	const auto CardAsset = Assets ? Assets->LoadModel( "StaticModel/TwoToneCard.obj" ) : nullptr; // 前後のガラスの間に挟む別モデル。
	const auto Panel = PanelAsset ? PanelAsset->CreateInstance() : nullptr; // 四つの材質範囲に同じ個体不透明度を指定する。
	const auto Card = CardAsset ? CardAsset->CreateInstance() : nullptr; // 従来の個体単位の半透明描画と混ぜる。
	const float32 PanelOpacity = Layout == "mixed-glass-fade" ? 0.5f : Layout == "mixed-glass-zero" ? 0.0f : 1.0f; // 検査する個体の不透明度。
	if ( !Panel || !Card || !Panel->GetAppearance().SetOpacity( PanelOpacity ) || !Card->GetAppearance().SetOpacity( 0.5f ) )
	{
		OutError = "Could not prepare the layered panel and middle glass.";
		return false;
	}
	const FTransform CardPose( FVector3::Zero, FQuaternion::Identity, FVector3( 1.3f, 0.85f, 1.0f ) ); // 中央のガラスからはみ出した部分には前後の材質だけが見える。
	if ( Layout == "mixed-glass-reversed" )
	{
		PlaceSceneModel( GameScene, *this, Card, CardPose );
	}
	PlaceSceneModel( GameScene, *this, Panel, FTransform( FVector3::Zero, FQuaternion::Identity ) );
	if ( Layout != "mixed-glass-reversed" )
	{
		PlaceSceneModel( GameScene, *this, Card, CardPose );
	}
	return true;
}

void CStaticModelSceneView::PrepareComparisonLights( int32 Count )
{
	// 同じ球を使い、灯数を一つ増やしても、それ以前の光と区画の境界を変えない。
	const FVector3 Position( 0.0f, 0.0f, -2.5f ); // 板を照らすカメラ側の点。
	constexpr float32 Radius = 5.0f; // 透明な外周まで届き、遠方の区画には届かない半径。
	Ambient = FColor( 0.15f, 0.15f, 0.15f );
	Lights.Reset();
	Lights.Reserve( Count );
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		// 25 灯目を一覧の末尾で失うと、不透明・半透明のどちらにも色差が出る。
		const FColor Color = Index == 24 ? FColor( 0.24f, 1.50f, 1.20f ) : FColor( 0.013f, 0.010f, 0.008f );
		FLight Point = FLight::MakePoint( Position, Radius, Color ); // 各板の中央から外周まで照らす。
		Point.QuadraticAttenuation = 0.08f;
		Lights.Add( Point );
	}
}

void CStaticModelSceneView::RecordModel( FDrawContext& Draw, int32 Handle, const FMatrix4x4& World ) const
{
	// オブジェクトだけを撮影する場合も、ほかのオブジェクトのカメラや照明には依存しない。
	const FCameraScope CameraScope( Draw, Camera );
	Draw.DefaultLight( false );
	Draw.AmbientLight( Ambient );
	int32 NumPushed = 0; // この範囲で記録できた光だけを描画直後に外す。
	for ( const FLight& Light : Lights )
	{
		if ( Draw.PushLight( Light ) )
		{
			++NumPushed;
		}
	}
	Draw.Model( Handle, World );
	for ( int32 Index = 0; Index < NumPushed; ++Index )
	{
		Draw.PopLight();
	}
}

bool CStaticModelSceneView::PrepareRefraction( CScene& GameScene, const FString& Position, FString& OutError )
{
	Surfaces.Reset();
	MaterialBindings.Reset();
	GlassMaterial.Reset();
	if ( Position.IsEmpty() )
	{
		return true;
	}
	if ( Position == "slot-base" )
	{
		return AddBoundCard( GameScene, Position, {}, OutError );
	}

	CMaterialSubsystem* Materials = GetAppSubsystem<CMaterialSubsystem>(); // 見本とゲームで共有する実際のガラス材質。
	const auto Glass = Materials ? Materials->LoadMaterial( "Engine:/Materials/Surface/Glass.gxmaterial" ) : nullptr; // 生成済みの Substrate 材質定義。
	GlassMaterial = Glass ? CMaterial::CreateInstance( Glass ) : nullptr;
	const bool bModelSlot = Position.StartsWith( "slot" ); // モデルの指定材質を置き換える比較配置。
	const bool bNeutral = Position == "neutral"; // 同じ板を色や方向を変えずに透過させる対照。
	const FVector4 Tint = bNeutral ? FVector4( 1.0f ) : FVector4( 0.55f, 0.86f, 0.97f, 1.0f ); // 背景色への吸収を比較できるガラスの色。
	if ( !GlassMaterial || !GlassMaterial->SetVector( "Transmittance", Tint ) || !GlassMaterial->SetScalar( "ReferenceDistance", 0.2f ) || !GlassMaterial->SetScalar( "Thickness", 0.16f ) || !GlassMaterial->SetScalar( "SphereRadius", 0.0f ) || !GlassMaterial->SetScalar( "IOR", bNeutral || bModelSlot ? 1.0f : 1.52f ) || !GlassMaterial->SetScalar( "Roughness", bNeutral ? 0.0f : 0.16f ) || !GlassMaterial->SetScalar( "MicroNormalStrength", bNeutral ? 0.0f : 0.002f ) || !GlassMaterial->PrepareShaders() )
	{
		OutError = "Could not prepare the refractive Substrate Glass material.";
		return false;
	}
	if ( bModelSlot )
	{
		return AddBoundCard( GameScene, Position, GlassMaterial, OutError );
	}
	const float32 FirstDepth = Position == "behind" || Position == "layers" ? 0.5f : Position == "middle" ? -0.5f : -1.5f; // 不透明板または通常の半透明板の前後に置く。
	const auto Add = [&]( float32 Depth )
	{
		FModelSceneSurfaceDraw Surface; // 深度と背景色の入力は材質定義から決める。
		if ( !GlassMaterial->ConfigureModelSceneSurface( Surface ) )
		{
			return false;
		}
		Surface.WorldCenter = FVector3( 0.0f, 0.0f, Depth );
		Surface.Record = [this, Depth]( FDrawContext& Draw, const FModelSceneSurfaceInputs& Inputs )
		{
			FMaterialSceneState Scene; // 通常モデルと同じ視点で、奥までの合成色と不透明深度を読む。
			Scene.SetCamera( Inputs.Camera, Inputs.Viewport );
			Scene.OpaqueColor = Inputs.BackgroundColor;
			Scene.OpaqueDepthImage = Inputs.OpaqueDepth;
			return RecordMaterialCard( Draw, *GlassMaterial, Scene, Depth );
		};
		Surfaces.Add( MoveTemp( Surface ) );
		return true;
	};
	// 二枚の配置は手前から登録し、実際の処理で登録順が逆になることも確認する。
	if ( !Add( Position == "layers" ? -1.5f : FirstDepth ) || ( Position == "layers" && !Add( FirstDepth ) ) )
	{
		OutError = "Could not classify Glass for the model scene.";
		return false;
	}
	return true;
}

bool CStaticModelSceneView::AddStandardSurface( CScene& GameScene, const FString& Kind, FString& OutError )
{
	FMaterialDefinition Definition; // 実際のゲームと同じグラフの入力から材質を生成する。
	Definition.Name = "CardSurface";
	Definition.Domain = EMaterialDomain::Surface;
	Definition.Shading = Kind == "unlit" ? EMaterialShading::Unlit : EMaterialShading::DefaultLit;
	Definition.SurfaceBlend = Kind == "masked" ? EMaterialSurfaceBlend::Masked : EMaterialSurfaceBlend::Opaque;
	auto& Graph = Definition.Graph; // 全方式で同じ色と世界法線を指定する。
	const auto SetVector = [&]( const char* Pin, const FVector4& Value )
	{
		const int32 Id = Graph.AddNode( EMaterialNodeKind::Constant, {}, Value ); // 三成分の出力。
		Graph.FindNode( Id )->ValueComponents = 3;
		Graph.SetOutput( Pin, Id );
	};
	SetVector( "Emissive", FVector4( 0.04f, 0.12f, 0.08f, 0.0f ) );
	if ( Kind != "unlit" )
	{
		SetVector( "BaseColor", FVector4( 0.15f, 0.65f, 0.38f, 0.0f ) );
		SetVector( "Normal", FVector4( 0.0f, 0.0f, -1.0f, 0.0f ) );
		Graph.SetOutput( "Metallic", Graph.AddNode( EMaterialNodeKind::ScalarParameter, "Metallic", FVector4( Kind == "metal" ? 1.0f : 0.0f ) ) );
		Graph.SetOutput( "Roughness", Graph.AddNode( EMaterialNodeKind::ScalarParameter, "Roughness", FVector4( 0.65f ) ) );
	}
	if ( Kind == "masked" )
	{
		const int32 Height = Graph.AddNode( EMaterialNodeKind::Mask, "y" ); // 板の上半分だけを残す。
		Graph.Connect( Height, 0, Graph.AddNode( EMaterialNodeKind::WorldPosition ) );
		Graph.SetOutput( "Opacity", Height );
		Definition.OpacityCutoff = 0.0f;
	}
	const auto Material = CMaterial::Create( Definition ); // 画素シェーダーは使う方式だけを準備する。
	if ( !Material || !Material->IsValid() )
	{
		OutError = "Could not create the standard model surface.";
		return false;
	}
	return AddBoundCard( GameScene, Kind, Material, OutError );
}

bool CStaticModelSceneView::AddBoundCard( CScene& GameScene, const FString& Position, const TSharedPtr<CMaterial>& Material, FString& OutError )
{
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>(); // 二材質を持つ既存の見本モデルを共有する。
	const auto Source = Assets ? Assets->LoadModel( "StaticModel/TwoToneCard.obj" ) : nullptr; // 材質を替える個体と比較用の個体の元形状。
	const auto Card = Source ? Source->CreateInstance() : nullptr; // 左半分の Gold だけを置き換える個体。
	const auto Twin = Source ? Source->CreateInstance() : nullptr; // 同じ形状を持ち、通常材質を両方描く個体。
	const int32 Gold = Source ? Source->FindMaterial( "Gold" ) : INDEX_NONE; // モデルの材質名から得た番号。
	const float32 Opacity = Position == "slot-zero" ? 0.0f : ( Position == "slot-fade" || Position == "fade" ) ? 0.5f : 1.0f; // 置換した材質にも適用する個体の不透明度。
	if ( !Card || !Twin || Gold == INDEX_NONE || !Card->GetAppearance().SetOpacity( Opacity ) )
	{
		OutError = "Could not prepare two shared model cards and the Gold material slot.";
		return false;
	}
	PlaceSceneModel( GameScene, *this, Card, FTransform( FVector3( 0.0f, 0.0f, -1.5f ), FQuaternion::Identity, FVector3( 1.35f, 0.50f, 1.0f ) ) );
	PlaceSceneModel( GameScene, *this, Twin, FTransform( FVector3( 2.1f, 0.0f, -1.5f ), FQuaternion::Identity, FVector3( 0.38f, 0.50f, 1.0f ) ) );
	if ( Material )
	{
		MaterialBindings.Add( { Card, Gold, Material } );
	}
	return true;
}

bool CStaticModelSceneView::RecordForwardMaterial( FDrawContext& Draw, const FCamera& InCamera, const FCameraViewport& Viewport ) const
{
	FMaterialSceneState Scene; // モデルと同じ投影を材質の頂点シェーダーへ渡す。
	Scene.SetCamera( InCamera, Viewport );
	Scene.LightDirection = FVector3( -0.3f, -0.6f, 0.74f ).Normalized();
	return RecordMaterialCard( Draw, *ForwardOpaqueMaterial, Scene, ForwardMaterialDepth );
}

bool CStaticModelSceneView::RecordView( TArrayView<const FDrawSpan> Spans, FDrawContext& Output, FString& OutError, FSceneViewContext* ViewContext )
{
	const uint64 Previous = View.GetGeneration(); // 計測表示とライト一覧の読み戻しを描画先の版に合わせる。
	// この記録の間だけ、合成後の入口へ追加する。別ビューには重ねない。
	auto* Passes = PostView ? GetAppSubsystem<CModelScenePassSubsystem>() : nullptr; // アプリが終了するまで共有される登録先。
	const uint64 Handle = Passes ? Passes->GetPostViewDelegate().Add( [this]( CRenderGraphBuilder& Graph, const FModelSceneGraphInputs& Images )
	{
		return Images.Renderer != &View.GetRenderer() || PostView( Graph, Images );
	} ) : 0;
	if ( PostView && !Handle )
	{
		OutError = "Could not register the model preview.";
		return false;
	}
	const bool bRecorded = View.Record( Spans, Output, Path, Camera, FColor32( 22, 27, 37 ), OutError, bShowTimings ? &Timings : nullptr, ForwardOpaque, Surfaces, MaterialBindings, SetupGraph, bDepthPrepass, ViewContext ); // 失敗時も登録を外す。
	if ( Handle )
	{
		Passes->GetPostViewDelegate().Remove( Handle );
	}
	if ( !bRecorded )
	{
		return false;
	}
	if ( Previous != View.GetGeneration() )
	{
		LightListText.Reset();
		if ( bShowTimings )
		{
			DisplayedSample = 0;
			DisplayedDrops = 0;
			LoggedSample = 0;
			TimingText = "GPU timings: waiting for a completed frame.";
		}
	}
	else if ( bCompareLights && bReportedReady && LightListText.IsEmpty() )
	{
		// 初期化直後の空画像は読まない。前回の描画で生成した静止シーンの一覧を採取する。
		ReadLightList();
	}
	if ( bShowTimings )
	{
		UpdateTimingDisplay();
	}
	return true;
}

void CStaticModelSceneView::ReadLightList()
{
	const char* PathName = NSceneRenderPath::GetName( Path ); // この描画先に使った方式。
	if ( Path == ESceneRenderPath::Forward || Path == ESceneRenderPath::Deferred )
	{
		LightListText = FString::Printf( "%s | Evaluating all %d local lights", PathName, Lights.Num() );
		return;
	}
	FTileLightListStats Stats; // 前回の GPU 描画で全灯評価の印が付いた区画を数える。
	if ( !View.GetRenderer().ReadLightListStats( Stats ) )
	{
		LightListText = "GPU light-list readback unavailable.";
		LOG( LogTemp, Warning, "StaticModel: GPU light-list unavailable for path=%s", PathName );
		return;
	}
	LightListText = FString::Printf( "GPU light list | %s | %d local lights | %d/%d clusters evaluate all lights (capacity %d)", PathName, Lights.Num(), Stats.NumOverflowedClusters, Stats.NumClusters, Stats.MaxLightsPerCluster );
	LOG( LogTemp, Log, "StaticModel: GPU light-list path=%s local-lights=%d capacity=%d clusters=%d overflow=%d", PathName, Lights.Num(), Stats.MaxLightsPerCluster, Stats.NumClusters, Stats.NumOverflowedClusters );
}

void CStaticModelSceneView::UpdateTimingDisplay()
{
	if ( !Timings.IsSupported() )
	{
		constexpr const char* Unavailable = "GPU timings unavailable on this view."; // GPU の計測を使えない状態を待機と区別する。
		if ( TimingText != Unavailable )
		{
			TimingText = Unavailable;
			LOG( LogTemp, Warning, "StaticModel: GPU timings unavailable for path=%s", NSceneRenderPath::GetName( Path ) );
		}
		return;
	}
	const FModelSceneGpuTimingResult& Result = Timings.GetLatest(); // GPU で全区間の計測が完了した最後の一回。
	const uint64 Dropped = Timings.GetDroppedSamples(); // 資源不足や計測失敗で結果が得られなかった回数。
	if ( Result.SampleId == DisplayedSample && Dropped == DisplayedDrops )
	{
		return;
	}
	DisplayedSample = Result.SampleId;
	DisplayedDrops = Dropped;
	if ( Result.SampleId == 0 )
	{
		TimingText = FString::Printf( "GPU timings: no completed sample (%llu skipped).", static_cast<unsigned long long>( Dropped ) );
		return;
	}
	// この方式または入力に含まれない区間は、0 ミリ秒の実測と区別する。
	const auto FormatMs = []( float64 Ms ) { return Ms < 0.0 ? FString( "-" ) : FString::Printf( "%.4f", Ms ); };
	const FString List = FormatMs( Result.LightListMs ); // ライト一覧の構築。
	const FString Opaque = FormatMs( Result.OpaqueMs ); // 不透明な形状の描画。
	const FString Deferred = FormatMs( Result.DeferredLightingMs ); // G-buffer に対する照明。
	const FString Translucent = FormatMs( Result.TranslucencyMs ); // 半透明面の合成。
	const char* PathName = NSceneRenderPath::GetName( Result.Path ); // 完了した計測を記録したときの描画方式。
	TimingText = FString::Printf( "GPU (ms) | %s | %d lights (%d local) | Light list %s | Opaque %s | Deferred light %s | Translucent %s", PathName, Result.NumLights, Result.NumLocalLights, *List, *Opaque, *Deferred, *Translucent );
	if ( Dropped > 0 )
	{
		TimingText += FString::Printf( " | Skipped %llu", static_cast<unsigned long long>( Dropped ) );
	}
	constexpr uint64 LogInterval = 8; // 初回の後は八回以上の間隔を空け、ログ自身の負荷を抑える。
	if ( LoggedSample == 0 || Result.SampleId - LoggedSample >= LogInterval )
	{
		LOG( LogTemp, Log, "StaticModel: GPU path=%s lights=%d light-list=%s opaque=%s deferred-light=%s translucent=%s local-lights=%d sample=%llu dropped=%llu", PathName, Result.NumLights, *List, *Opaque, *Deferred, *Translucent, Result.NumLocalLights, static_cast<unsigned long long>( Result.SampleId ), static_cast<unsigned long long>( Dropped ) );
		LoggedSample = Result.SampleId;
	}
}
