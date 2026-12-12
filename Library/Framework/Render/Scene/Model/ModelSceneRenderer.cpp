// SPDX-License-Identifier: MIT
#include "ModelSceneRenderer.h"
#include "ModelSceneCommands.h"
#include "Library/Framework/Render/Scene/SceneRenderer.h"
#include "Library/Framework/Render/Scene/SceneRenderPasses.h"
#include "Passes/ModelSceneRenderPasses.h"
#include "Passes/ModelScenePassSubsystem.h"
#include "Library/Framework/Render/Graph/RenderGraphBuilder.h"
#include "ModelSceneSurfaceInputs.h"
#include "Timing/ModelSceneGpuTimings.h"
#include "Library/Core/Interfaces/Render/IRenderTextureResources.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "MazigatiEngineShaderSources.generated.h"

namespace
{
	// 拡張がない場合も共通の順序を通す。資源宣言を作らず、一つの描画先を開いたまま直接記録する。
	class CDirectModelView final : public ISceneRenderPasses
	{
	public:
		// 今回の記録先と各段階の描画処理だけを借りる。
		CDirectModelView( FDrawContext& InDraw, const FModelSceneRenderPasses& InPasses ) : Draw( InDraw ), Passes( InPasses ) {}

		// 方式ごとの照明入力を準備する。
		bool PrepareView( CRenderGraphBuilder& ) override { return Passes.Lights( Draw ); }
		// 有効な場合だけ深度を先に埋める。
		bool RenderDepthPrepass( CRenderGraphBuilder& ) override { return !Passes.DepthPrepass || Passes.DepthPrepass( Draw ); }
		// Deferred は面情報、Forward は照明を含めた不透明面を記録する。
		bool RenderBasePass( CRenderGraphBuilder& ) override { return Passes.Geometry ? Passes.Geometry( Draw ) : Passes.Opaque( Draw ); }
		// Deferred 照明と、両方式の特殊材質を記録する。
		bool RenderLighting( CRenderGraphBuilder& ) override { return ( !Passes.Geometry || Passes.Opaque( Draw ) ) && Passes.SpecialOpaque( Draw ); }
		// 屈折で参照する深度が必要な場合だけ描画先を開き直す。
		bool PrepareTranslucency( CRenderGraphBuilder& ) override { return !Passes.OpaqueDepth || Passes.OpaqueDepth( Draw ); }
		// 不透明面と同じ深度に半透明面を重ねる。
		bool RenderTranslucency( CRenderGraphBuilder& ) override { return Passes.Translucency( Draw ); }
		// 色の描画先を閉じ、必要なら画面へ貼る。
		bool RenderFinish( CRenderGraphBuilder& ) override { return Passes.Composite( Draw ); }

	private:
		FDrawContext& Draw; // このビューの一括記録先。
		const FModelSceneRenderPasses& Passes; // 記録中だけ有効な処理。
	};

	// 理由を受け取る呼び出し元へ、失敗した操作を伝える。
	bool Fail( FString* OutMessage, const char* Reason )
	{
		if ( OutMessage )
		{
			*OutMessage = Reason;
		}
		return false;
	}

	// 特殊材質は描画先と深度・ブレンドの契約を変えず、三次元のシェーダー描画だけを記録する。
	bool IsSurfaceRange( const FDrawSpan& Span, int32 Start )
	{
		bool bValid = true; // 対象外の操作が一つでもあればビュー全体を中止する。
		int32 NumWords = 0; // 壊れた並びで途中までしか読めなかった場合も拒否する。
		ForEachDrawCommand( FDrawSpan{ Span.Words + Start, Span.NumWords - Start }, [&]( const FDrawCommandView& Command )
		{
			NumWords += Command.NumDataWords + 1;
			switch ( Command.Type )
			{
			case EDrawCommand::UseShader:
			case EDrawCommand::ShaderConstants:
			case EDrawCommand::ShaderTexture:
			case EDrawCommand::PrimitiveShader3D:
			case EDrawCommand::ShaderQuad3D:
			case EDrawCommand::Culling:
			case EDrawCommand::Filter:
			case EDrawCommand::TextureAddress:
				break;
			default:
				bValid = false;
				break;
			}
		} );
		return bValid && NumWords == Span.NumWords - Start;
	}
}

bool CModelSceneRenderer::CheckSupport( ESceneRenderPath Path, FString* OutMessage )
{
	if ( OutMessage )
	{
		OutMessage->Reset();
	}
	if ( Path > ESceneRenderPath::DeferredPlus )
	{
		return Fail( OutMessage, "Unknown model scene render path." );
	}
	const bool bDeferred = Path == ESceneRenderPath::Deferred || Path == ESceneRenderPath::DeferredPlus; // 面を記録してから光を当てる方式。
	const bool bClustered = Path == ESceneRenderPath::ForwardPlus || Path == ESceneRenderPath::DeferredPlus; // GPU で区画別の光を絞る方式。
	auto* Resources = GetAppSubsystem<IRenderTextureResources>(); // 描画先の対応状況を一度だけ問い合わせる窓口。
	FRenderTargetCapabilities Caps; // 実行中のバックエンドが公開している形式と枚数。
	if ( !Resources || !Resources->GetRenderTargetCapabilities( Caps ) )
	{
		return Fail( OutMessage, "The active backend cannot report render target capabilities for a model scene." );
	}
	if ( !Caps.bRGBA16FRenderTarget )
	{
		return Fail( OutMessage, "A model scene requires an RGBA16F color target." );
	}
	if ( bClustered && !Caps.bRGBA8RenderTarget )
	{
		return Fail( OutMessage, "Clustered lighting requires an RGBA8 light-list target." );
	}
	if ( bDeferred && ( Caps.MaxColorTargets < CGBuffer::NumTargets || !Caps.bRGBA8RenderTarget || !Caps.bR32FloatRenderTarget ) )
	{
		return Fail( OutMessage, "Deferred model rendering requires four simultaneous targets with RGBA8, RGBA16F and R32Float support." );
	}
	return true;
}

bool CModelSceneRenderer::Initialize( CAssetSubsystem& Assets, const FString& Name, ESceneRenderPath Path, const FCameraViewport& Viewport, FString* OutMessage, bool bDepthPrepass )
{
	if ( !IsInGameThread() )
	{
		return Fail( OutMessage, "Model scene resources must be initialized on the game thread." );
	}
	if ( Name.IsEmpty() || !Viewport.IsValid() || Viewport.Width > FRenderTargetDesc::MaxSize || Viewport.Height > FRenderTargetDesc::MaxSize )
	{
		return Fail( OutMessage, "A model scene needs a view name and a valid target size." );
	}
	if ( !CheckSupport( Path, OutMessage ) )
	{
		return false;
	}
	const bool bDeferred = Path == ESceneRenderPath::Deferred || Path == ESceneRenderPath::DeferredPlus; // 面を記録してから光を当てる方式。
	const bool bClustered = Path == ESceneRenderPath::ForwardPlus || Path == ESceneRenderPath::DeferredPlus; // GPUで区画別の光を絞る方式。

	CModelSceneRenderer Prepared; // 全資源の準備に成功してから入れ替える。
	const bool bModelsReady = bDeferred ? Prepared.Models.Initialize( OutMessage ) : Prepared.Models.InitializeVertex( OutMessage ); // Forward は照明側の画素シェーダーを使う。
	if ( !bModelsReady || !Prepared.Lighting.Initialize( Assets, Name + ".ModelLights", Viewport, bClustered, bDeferred, OutMessage ) )
	{
		return false;
	}
	if ( bDeferred && !Prepared.GBuffer.Create( Assets, Name + ".ModelGBuffer", Viewport.Width, Viewport.Height ) )
	{
		return Fail( OutMessage, "Could not allocate the model scene G-buffer." );
	}
	FRenderTargetDesc Desc; // 完成画像は四方式で同じ HDR 形式を使う。
	Desc.Width = Viewport.Width;
	Desc.Height = Viewport.Height;
	Desc.Format = ERenderTargetFormat::Float16;
	Desc.bAlpha = true;
	Desc.bDepth = !bDeferred;
	Prepared.Color = Assets.CreateRenderTarget( Name + ".ModelColor", Desc );
	if ( !Prepared.Color )
	{
		return Fail( OutMessage, "Could not allocate the model scene color target." );
	}
	if ( bDepthPrepass )
	{
		const FString Prepass = FString( NEngineShaderSources::Deferred_StaticModelInterface ) + "\n" + NEngineShaderSources::ModelScene_ModelDepthPrepass; // 頂点と被覆判定は本描画と共通。
		Prepared.PrepassSolid = CShader::Compile( EShaderStage::Pixel, FString( "#define STATIC_MODEL_MASKED 0\n" ) + Prepass, "main", OutMessage );
		if ( !Prepared.PrepassSolid )
		{
			return false;
		}
		Prepared.PrepassMasked = CShader::Compile( EShaderStage::Pixel, FString( "#define STATIC_MODEL_TEXTURED 1\n#define STATIC_MODEL_MASKED 1\n" ) + Prepass, "main", OutMessage );
		if ( !Prepared.PrepassMasked )
		{
			return false;
		}
	}
	Prepared.RenderPath = Path;
	Prepared.TargetName = Name;
	*this = MoveTemp( Prepared );
	if ( OutMessage )
	{
		*OutMessage = FString();
	}
	return true;
}

bool CModelSceneRenderer::PrepareSurfaceInputs( CAssetSubsystem& Assets, TArrayView<const FModelSceneSurfaceDraw> Surfaces, FString* OutMessage, TArrayView<const FModelSceneSurfaceDraw> BoundSurfaces )
{
	if ( !IsInGameThread() || !Color )
	{
		return Fail( OutMessage, "Initialize the model scene on the game thread before preparing its surface inputs." );
	}
	bool bNeedsDepth = false; // 一つでも要求するなら、同じ画像をすべての半透明で使う。
	bool bNeedsColor = false; // 合成色の複製先は、描画順に繰り返し使う。
	for ( const auto Draws : { Surfaces, BoundSurfaces } )
	{
		for ( const auto& Surface : Draws )
		{
			bNeedsDepth |= Surface.bNeedsOpaqueDepth;
			bNeedsColor |= Surface.bNeedsBackgroundColor;
		}
	}
	if ( ( !bNeedsDepth || OpaqueDepth ) && ( !bNeedsColor || BackgroundColor ) )
	{
		return true;
	}
	auto NewDepth = OpaqueDepth; // 全資源に成功してから保持する。
	auto NewPixel = DepthPixel; // 深度と同じ寿命で保持する変換シェーダー。
	auto NewBackground = BackgroundColor; // 同じ大きさの RGBA16F。
	FRenderTargetDesc Desc = Color->GetDesc(); // 場面と同じ画素位置で参照する。
	Desc.bDepth = false;
	if ( bNeedsColor && !NewBackground )
	{
		NewBackground = Assets.CreateRenderTarget( TargetName + ".SurfaceBackground", Desc );
		if ( !NewBackground )
		{
			return Fail( OutMessage, "Could not allocate the model scene background color." );
		}
	}
	if ( bNeedsDepth && !NewDepth )
	{
		auto* Resources = GetAppSubsystem<IRenderTextureResources>(); // 深度を色として読めるか確認する窓口。
		FRenderTargetCapabilities Caps; // この深度変換に必要な形式の対応。
		if ( !Resources || !Resources->GetRenderTargetCapabilities( Caps ) || !Caps.bR32FloatRenderTarget || !Caps.bReadableDepthD32 )
		{
			return Fail( OutMessage, "Model scene surfaces require readable D32 and a R32Float target." );
		}
		Desc.Format = ERenderTargetFormat::Float32;
		Desc.Channels = 1;
		Desc.bAlpha = false;
		NewDepth = Assets.CreateRenderTarget( TargetName + ".SurfaceOpaqueDepth", Desc );
		if ( !NewDepth )
		{
			return Fail( OutMessage, "Could not allocate the model scene opaque depth image." );
		}
		NewPixel = CShader::Compile( EShaderStage::Pixel, NEngineShaderSources::ModelScene_ModelSceneOpaqueDepth, "main", OutMessage );
		if ( !NewPixel )
		{
			return false;
		}
	}
	OpaqueDepth = MoveTemp( NewDepth );
	DepthPixel = MoveTemp( NewPixel );
	BackgroundColor = MoveTemp( NewBackground );
	return true;
}

bool CModelSceneRenderer::RecordOpaqueDepth( FDrawContext& Draw, const CRenderTarget& Owner, const FCamera& Camera, const FCameraViewport& Viewport ) const
{
	if ( !Draw.PushTarget( OpaqueDepth ) )
	{
		return false;
	}
	Draw.Blend( EDrawBlend::Opaque );
	Draw.Depth( FDepthState::Disabled() );
	Draw.Culling( EDrawCulling::None );
	const FVector4 Planes( Camera.Near, Camera.Far, 0.0f, 0.0f ); // 透視投影の逆算に使う二距離。
	const bool bRecorded = Draw.UsePixelShader( DepthPixel->GetShaderHandle() ) && Draw.ShaderConstants( EShaderStage::Pixel, 4, Planes ) && Draw.ShaderTargetDepth( 0, Owner.GetImageHandle() ) && Draw.ShaderRect( 0.0f, 0.0f, static_cast<float32>( Viewport.Width ), static_cast<float32>( Viewport.Height ) ); // D32 の全画素を同じ位置の R32Float に書く。
	Draw.StopUsingShaderTexture( 0 );
	Draw.StopUsingPixelShader();
	Draw.PopTarget();
	return bRecorded;
}

bool CModelSceneRenderer::RecordModels( FDrawContext& Draw, const CModelSceneCommands& Scene, TArrayView<const FModelSceneDrawRange> Ranges, bool bTranslucent, bool bDepthOnly ) const
{
	if ( bTranslucent )
	{
		Draw.Blend( EDrawBlend::Alpha );
		Draw.Depth( FDepthState::ReadOnly() ); // 両方式の半透明面は、不透明な通常材質と特殊材質の深度で遮る。
	}
	else if ( HasDepthPrepass() && !bDepthOnly )
	{
		FDepthState Equal = FDepthState::ReadOnly(); // 同じ頂点変換で決まった最前面だけを照らす。
		Equal.Compare = EDrawCompare::Equal;
		Draw.Depth( Equal );
	}
	else
	{
		Draw.Depth( FDepthState::Normal() );
	}
	Draw.Culling( EDrawCulling::None );
	Draw.Filter( EDrawFilter::Bilinear );
	Draw.TextureAddress( EDrawTextureAddress::Clamp );
	const FShaderHandle Solid = bDepthOnly ? PrepassSolid->GetShaderHandle() : Lighting.GetForwardPixel( false, bTranslucent ); // Deferred の不透明面は既定の G-buffer 出力を使う。
	const FShaderHandle Textured = bDepthOnly ? PrepassSolid->GetShaderHandle() : Lighting.GetForwardPixel( true, bTranslucent ); // 拡散画像を持つ材質用。
	const FShaderHandle Masked = bDepthOnly ? PrepassMasked->GetShaderHandle() : Lighting.GetForwardPixel( true, bTranslucent, true ); // 個体の透明度にかかわらず同じ材質の穴を開ける。
	for ( const auto& Range : Ranges )
	{
		const int32 Index = Range.ModelIndex; // 形状・変換・個体不透明度はすべて同じ配置から取る。
		const auto& Mesh = Scene.GetMesh( Index ); // このフレームで固定した全段の形状。
		const auto& World = Scene.GetWorld( Index ); // 範囲中心の計算と同じ配置。
		const float32 Opacity = Scene.GetOpacity( Index ); // 合成材質に一度だけ掛ける係数。
		if ( Range.SectionIndex == INDEX_NONE )
		{
			if ( !Models.Record( Draw, Mesh, World, Scene.GetCamera(), Scene.GetViewport(), Solid, Textured, 0, Opacity, Masked ) )
			{
				return false;
			}
		}
		else if ( !Models.RecordSection( Draw, Mesh, World, Scene.GetCamera(), Scene.GetViewport(), Scene.GetLevel( Index ), Range.SectionIndex, Solid, Textured, 0, Opacity, Masked ) )
		{
			return false;
		}
	}
	return true;
}

bool CModelSceneRenderer::Record( FDrawContext& Draw, const CModelSceneCommands& Scene, FColor32 Background, FString* OutMessage, CModelSceneGpuTimings* Timings, bool bCompositeToOutput, const ModelSceneForwardOpaquePass& ForwardOpaque, TArrayView<const FModelSceneSurfaceDraw> Surfaces, const ModelSceneGraphSetup& SetupGraph, FSceneViewContext* ViewContext ) const
{
	if ( !Color || Scene.GetNumModels() == 0 )
	{
		return Fail( OutMessage, "Initialize the renderer and capture a model scene before recording." );
	}
	const FCameraViewport& Viewport = Scene.GetViewport(); // カメラによる描画と全画面照明は同じ解像度で記録する。
	if ( Viewport.Width != Color->GetDesc().Width || Viewport.Height != Color->GetDesc().Height )
	{
		return Fail( OutMessage, "The captured view size differs from the model scene target." );
	}
	if ( Scene.GetLights().Num() > CModelSceneLighting::MaxLights )
	{
		return Fail( OutMessage, "A model scene supports at most 254 active lights, including directional lights." );
	}
	struct FSortedSurface
	{
		int32 Index; // 呼び出し元の登録番号。同じ深度では先に登録した面を先に描く。
		float32 Depth; // カメラの前方方向に測った距離。
	};
	CModelScenePassSubsystem* Extensions = IsInGameThread() ? GetAppSubsystem<CModelScenePassSubsystem>() : nullptr; // アプリが共有する拡張口はゲームスレッドからだけ参照する。
	const bool bBuildGraph = ViewContext || SetupGraph || ( Extensions && Extensions->HasBindings() ); // 拡張がなければ従来の一括記録を使う。
	const auto BoundSurfaces = Scene.GetBoundSurfaces(); // 元の材質から置き換えた、選択段の範囲。
	if ( !BoundSurfaces.IsEmpty() && !IsInGameThread() )
	{
		return Fail( OutMessage, "Bound model surfaces must be recorded on the game thread." );
	}
	if ( BoundSurfaces.Num() > TNumericLimits<int32>::Max() - Surfaces.Num() )
	{
		return Fail( OutMessage, "Too many model scene surfaces." );
	}
	const int32 NumSurfaces = BoundSurfaces.Num() + Surfaces.Num(); // 元のモデルに属する面を先に登録した順として扱う。
	const auto GetSurface = [&]( int32 Index ) -> const FModelSceneSurfaceDraw& { return Index < BoundSurfaces.Num() ? BoundSurfaces[Index] : Surfaces[Index - BoundSurfaces.Num()]; };
	TArray<FSortedSurface> TranslucentSurfaces; // 通常モデルの半透明範囲と奥行きを比較する。
	bool bNeedsDepth = false; // 不透明面の記録後に線形深度へ変換するか。
	for ( int32 Index = 0; Index < NumSurfaces; ++Index )
	{
		const auto& Surface = GetSurface( Index ); // 登録した一つの材質の記録と入力。
		if ( !Surface.Record || Surface.Class > ESceneDrawClass::Translucent || ( Surface.Class != ESceneDrawClass::Translucent && ( Surface.bNeedsOpaqueDepth || Surface.bNeedsBackgroundColor ) ) )
		{
			return Fail( OutMessage, "A model scene surface has an invalid class, callback or inputs." );
		}
		if ( Surface.Class == ESceneDrawClass::Translucent )
		{
			const float32 Depth = Surface.SortDepth.IsSet() ? Surface.SortDepth.GetValue() : FVector3::Dot( Surface.WorldCenter - Scene.GetCamera().Position, Scene.GetCamera().GetForward() ); // 通常モデルと同じ尺度で測る。
			if ( !NMath::IsFinite( Depth ) || ( Surface.bNeedsBackgroundColor && !BackgroundColor ) )
			{
				return Fail( OutMessage, "A translucent model scene surface has invalid depth or missing background color." );
			}
			TranslucentSurfaces.Add( { Index, Depth } );
			bNeedsDepth |= Surface.bNeedsOpaqueDepth;
		}
	}
	if ( bNeedsDepth && ( !OpaqueDepth || !DepthPixel ) )
	{
		return Fail( OutMessage, "Prepare the model scene surface opaque depth before recording." );
	}
	TranslucentSurfaces.Sort( []( const FSortedSurface& A, const FSortedSurface& B ) { return A.Depth == B.Depth ? A.Index < B.Index : A.Depth > B.Depth; } );
	const TArrayView<const FModelSceneDrawRange> TranslucentModels = Scene.GetTranslucentRanges(); // すでに奥から手前に並んでいる範囲。
	FModelSceneGpuTimingQueries Queries; // 確定したパスだけを計測する。
	// 各時計は同じ描画先の中で閉じる。GPUの対応や取得結果に通常の描画は依存しない。
	const auto Timed = [&]( FGpuTimestampHandle Query, auto&& RecordPass )
	{
		if ( !Query.IsValid() )
		{
			return RecordPass();
		}
		return Draw.BeginGpuTimestamp( Query ) && RecordPass() && Draw.EndGpuTimestamp( Query );
	};
	const auto RecordSurface = [&]( const FModelSceneSurfaceDraw& Surface, bool bWriteGBuffer = false )
	{
		const TSharedPtr<CRenderTarget> Empty; // 要求していない場面の画像は材質へ渡さない。
		const FModelSceneSurfaceInputs Inputs { Scene.GetCamera(), Viewport, Surface.bNeedsOpaqueDepth ? OpaqueDepth : Empty, Surface.bNeedsBackgroundColor ? BackgroundColor : Empty, Scene.GetLights(), &Scene.GetAmbient(), Surface.bStandardModel && !bWriteGBuffer ? &Lighting : nullptr, bWriteGBuffer }; // この面より奥まで記録した場面。
		if ( Surface.bNeedsBackgroundColor )
		{
			const int32 BeforeCopy = Draw.GetNumWords(); // 複写を記録できた場合だけ古い内容を読む危険がなくなる。
			Draw.CopyScreen( 0, 0, Viewport.Width, Viewport.Height, BackgroundColor );
			if ( Draw.GetNumWords() == BeforeCopy )
			{
				return false;
			}
		}
		const bool bTranslucent = Surface.Class == ESceneDrawClass::Translucent; // 半透明は不透明深度を照合するだけ。
		Draw.Depth( bTranslucent ? FDepthState::ReadOnly() : FDepthState::Normal() );
		Draw.Blend( bTranslucent ? EDrawBlend::Alpha : EDrawBlend::Opaque );
		Draw.Culling( EDrawCulling::None );
		Draw.Filter( EDrawFilter::Bilinear );
		Draw.TextureAddress( EDrawTextureAddress::Clamp );
		const int32 Start = Draw.GetNumWords(); // このコールバックが追加した命令だけを検査する。
		return Surface.Record( Draw, Inputs ) && IsSurfaceRange( Draw.GetCommands(), Start );
	};
	const auto RecordOpaque = [&]()
	{
		return Timed( Queries.Opaque, [&]()
		{
			if ( !RecordModels( Draw, Scene, Scene.GetOpaqueRanges(), false ) )
			{
				return false;
			}
			bool bRestoreList = false; // 材質の画像が一覧と同じ段を使った場合に備えて戻す。
			for ( const auto& Surface : BoundSurfaces )
			{
				if ( !Surface.bStandardModel || Surface.Class == ESceneDrawClass::Translucent )
				{
					continue;
				}
				if ( !RecordSurface( Surface, GBuffer.IsValid() ) )
				{
					return false;
				}
				bRestoreList = true;
			}
			return !bRestoreList || Lighting.BindLightList( Draw );
		} );
	};
	const auto& Lights = Scene.GetLights(); // 方向光を含む、このビューの照明。
	const auto& DepthOwner = GBuffer.IsValid() ? GBuffer.GetTarget( EGBufferTarget::Albedo ) : Color; // 通常材質と特殊材質が共用する D32。
	const auto RecordLights = [&]()
	{
		Draw.Blend( EDrawBlend::Opaque );
		return Lighting.RecordLights( Draw, Scene.GetCamera(), Lights.GetData(), Lights.Num(), Scene.GetAmbient(), Queries.LightList ) || Fail( OutMessage, "Invalid model scene lights, camera or light count." );
	};
	// 同じ D32 を使う通常材質だけを先に描く。個別の Surface は本描画で通常の深度比較を行う。
	const auto RecordPrepass = [&]()
	{
		if ( !Draw.PushTarget( DepthOwner ) )
		{
			return false;
		}
		Draw.Clear( GBuffer.IsValid() ? FColor32( 0, 0, 0, 255 ) : Background );
		Draw.ClearDepth();
		Draw.Blend( EDrawBlend::Opaque );
		if ( !RecordModels( Draw, Scene, Scene.GetOpaqueRanges(), false, true ) )
		{
			return Fail( OutMessage, "Could not record model depth prepass." );
		}
		Draw.StopUsingVertexShader();
		Draw.StopUsingPixelShader();
		Draw.PopTarget();
		return true;
	};
	const auto RecordGeometry = [&]()
	{
		Draw.Blend( EDrawBlend::Opaque );
		if ( !GBuffer.BeginGeometryPass( Draw, !HasDepthPrepass() ) || !RecordOpaque() )
		{
			return Fail( OutMessage, "Could not record model geometry into the G-buffer." );
		}
		GBuffer.EndGeometryPass( Draw );
		return true;
	};
	const auto RecordColor = [&]()
	{
		if ( bBuildGraph )
		{
			Draw.Blend( EDrawBlend::Opaque );
			if ( !Lighting.RecordLights( Draw, Scene.GetCamera(), Lights.GetData(), Lights.Num(), Scene.GetAmbient(), {}, false ) )
			{
				return false;
			}
		}
		const bool bColorReady = GBuffer.IsValid() ? Draw.PushTargetWithDepth( Color, GBuffer.GetTarget( EGBufferTarget::Albedo ), Background ) : Draw.PushTarget( Color ); // 方式が違っても不透明面の深度を合成へ渡す。
		if ( !bColorReady )
		{
			return Fail( OutMessage, "Invalid model scene color or depth target." );
		}
		if ( GBuffer.IsValid() )
		{
			Draw.Depth( FDepthState::Disabled() );
			if ( !Timed( Queries.DeferredLighting, [&]() { return Lighting.RecordDeferred( Draw, GBuffer, Scene.GetCamera() ); } ) )
			{
				return Fail( OutMessage, "Could not record deferred lighting." );
			}
		}
		else
		{
			if ( !HasDepthPrepass() )
			{
				Draw.Clear( Background );
				Draw.ClearDepth();
			}
			if ( !RecordOpaque() )
			{
				return Fail( OutMessage, "Could not record forward model geometry." );
			}
		}
		return true;
	};
	const auto RecordSpecial = [&]()
	{
		if ( ForwardOpaque )
		{
			Draw.Depth( FDepthState::Normal() );
			Draw.Culling( EDrawCulling::None );
			Draw.Filter( EDrawFilter::Bilinear );
			Draw.TextureAddress( EDrawTextureAddress::Clamp );
			const int32 Start = Draw.GetNumWords(); // コールバックが加えた命令だけを検査する。
			if ( !ForwardOpaque( Draw, Scene.GetCamera(), Viewport ) || !IsSurfaceRange( Draw.GetCommands(), Start ) )
			{
				return Fail( OutMessage, "Could not record the forward-only opaque material pass." );
			}
			Draw.Filter( EDrawFilter::Nearest );
		}
		for ( const ESceneDrawClass Class : { ESceneDrawClass::Opaque, ESceneDrawClass::Masked } )
		{
			for ( int32 Index = 0; Index < NumSurfaces; ++Index )
			{
				const auto& Surface = GetSurface( Index ); // 共用の深度へ書く手前の特殊材質。
				if ( Surface.Class != Class || ( Index < BoundSurfaces.Num() && Surface.bStandardModel ) )
				{
					continue;
				}
				if ( !RecordSurface( Surface ) )
				{
					return Fail( OutMessage, "Could not record a forward opaque or masked model scene surface." );
				}
			}
		}
		return true;
	};
	const auto RecordDepth = [&]()
	{
		return RecordOpaqueDepth( Draw, *DepthOwner, Scene.GetCamera(), Viewport ) || Fail( OutMessage, "Could not record model scene opaque depth conversion." );
	};
	const auto Reopen = [&]()
	{
		Draw.Blend( EDrawBlend::Opaque );
		return GBuffer.IsValid() ? Draw.PushTargetWithDepth( Color, DepthOwner ) : Draw.PushTarget( Color );
	};
	const auto RecordTransparent = [&]()
	{
		bool bRestoreLights = bBuildGraph || ForwardOpaque || bNeedsDepth || NumSurfaces > TranslucentSurfaces.Num(); // 扱う画像や定数を変更した後だけ復元する。
		if ( !TranslucentModels.IsEmpty() || !TranslucentSurfaces.IsEmpty() )
		{
			const auto RecordTranslucency = [&]()
			{
				int32 NextModel = 0; // 通常モデルの未処理の先頭。
				const auto RestoreLights = [&]()
				{
					// 利用者のパスで変更できる定数と画像を戻す。区画別の一覧は再計算しない。
					if ( !bRestoreLights )
					{
						return true;
					}
					bRestoreLights = false;
					return Lighting.RecordLights( Draw, Scene.GetCamera(), Lights.GetData(), Lights.Num(), Scene.GetAmbient(), {}, false );
				};
				const auto RecordModelRun = [&]( int32 EndModel )
				{
					if ( EndModel == NextModel )
					{
						return true;
					}
					if ( !RestoreLights() )
					{
						return false;
					}
					const bool bRecorded = RecordModels( Draw, Scene, TranslucentModels.Slice( NextModel, EndModel - NextModel ), true ); // 連続する範囲の設定を共有する。
					NextModel = EndModel;
					return bRecorded;
				};
				for ( const auto& Sorted : TranslucentSurfaces )
				{
					int32 EndModel = NextModel; // 次の特殊材質より奥、または同じ深度のモデルを先に置く。
					while ( EndModel < TranslucentModels.Num() && TranslucentModels[EndModel].SortDepth >= Sorted.Depth )
					{
						++EndModel;
					}
					const auto& Surface = GetSurface( Sorted.Index ); // 直前の特殊材質が照明定数を変更した場合に復元する。
					if ( !RecordModelRun( EndModel ) )
					{
						return false;
					}
					if ( Surface.bStandardModel && !RestoreLights() )
					{
						return false;
					}
					if ( !RecordSurface( Surface ) )
					{
						return false;
					}
					bRestoreLights = true;
				}
				return RecordModelRun( TranslucentModels.Num() );
			};
			if ( !Timed( Queries.Translucency, RecordTranslucency ) )
			{
				return Fail( OutMessage, "Could not record sorted translucent model scene geometry and surfaces." );
			}
			Draw.Blend( EDrawBlend::Opaque );
			Draw.Depth( FDepthState::Normal() );
			if ( GBuffer.IsValid() )
			{
				Draw.Filter( EDrawFilter::Nearest );
			}
		}
		return true;
	};
	const auto CloseColor = [&]()
	{
		Draw.StopUsingVertexShader();
		Draw.StopUsingPixelShader();
		Draw.StopUsingShaderTexture( 4 ); // 次のパスが再びこの画像へ一覧を書けるようにする。
		Draw.PopTarget();
	};
	const auto Composite = [&]()
	{
		Draw.Blend( EDrawBlend::Opaque );
		const int32 BeforeImage = Draw.GetNumWords(); // 貼り付けに失敗したときもパス全体を戻す。
		Draw.Image( 0.0f, 0.0f, Color );
		return Draw.GetNumWords() != BeforeImage || Fail( OutMessage, "Could not record the model scene image." );
	};

	FModelSceneRenderPasses Passes; // 方式による処理の違いだけを登録する。
	Passes.Lights = [&]( FDrawContext& ) { return RecordLights(); };
	if ( HasDepthPrepass() )
	{
		Passes.DepthPrepass = [&]( FDrawContext& ) { return RecordPrepass(); };
	}
	if ( GBuffer.IsValid() )
	{
		Passes.Geometry = [&]( FDrawContext& ) { return RecordGeometry(); };
	}
	FModelSceneGraphInputs Images; // 利用者が記録を終えるまで有効なビューの参照。
	CRenderGraphBuilder Graph; // 共通の順序は SceneRenderer.cpp、モデルの入出力は Passes/ModelSceneRenderPasses.cpp で決める。
	if ( bBuildGraph )
	{
		Images.Renderer = this;
		Images.Scene = &Scene;
		Images.Path = RenderPath;
		Images.bCompositeToOutput = bCompositeToOutput;
		Images.Color = Color->GetImageHandle();
		Images.DepthOwner = DepthOwner->GetImageHandle();
		if ( GBuffer.IsValid() )
		{
			Images.GBuffer = &GBuffer;
		}
		if ( Lighting.GetLightList() )
		{
			Images.LightList = Lighting.GetLightList()->GetImageHandle();
		}
		if ( bNeedsDepth )
		{
			Images.OpaqueDepth = OpaqueDepth->GetImageHandle();
		}

		// 利用者のパスが独立して描画先を開けるよう、標準の色パスごとに閉じる。
		const auto ColorPass = [&]( auto Body, bool bLoad )
		{
			return [&, Body, bLoad]( FDrawContext& )
			{
				if ( ( bLoad && !Reopen() ) || !Body() )
				{
					return false;
				}
				CloseColor();
				return true;
			};
		};
		Passes.Opaque = ColorPass( RecordColor, false );
		Passes.SpecialOpaque = ColorPass( RecordSpecial, true );
		if ( bNeedsDepth )
		{
			Passes.OpaqueDepth = [&]( FDrawContext& ) { return RecordDepth(); };
		}
		Passes.Translucency = ColorPass( RecordTransparent, true );
		if ( bCompositeToOutput )
		{
			Passes.Composite = [&]( FDrawContext& ) { return Composite(); };
		}
		if ( !BuildModelSceneRenderGraph( Graph, Images, Passes, Extensions, OutMessage, ViewContext ) )
		{
			return false;
		}
		if ( SetupGraph && !SetupGraph( Graph, Images ) )
		{
			return Fail( OutMessage, "Could not configure the model scene graph." );
		}
	}
	else
	{
		Passes.Opaque = [&]( FDrawContext& ) { return RecordColor(); };
		Passes.SpecialOpaque = [&]( FDrawContext& ) { return RecordSpecial(); };
		if ( bNeedsDepth )
		{
			Passes.OpaqueDepth = [&]( FDrawContext& Target )
			{
				Target.PopTarget();
				return RecordDepth() && Reopen();
			};
		}
		Passes.Translucency = [&]( FDrawContext& ) { return RecordTransparent(); };
		Passes.Composite = [&]( FDrawContext& )
		{
			CloseColor();
			return !bCompositeToOutput || Composite();
		};
	}
	const auto RecordStandard = [&]()
	{
		CDirectModelView Direct( Draw, Passes ); // 時間計測の命令が入らず再試行する場合も同じ順番で記録する。
		return CSceneRenderer::BuildView( Direct, Graph, nullptr, OutMessage );
	};
	if ( Timings && IsInGameThread() && !Graph.HasDrawReplacements() )
	{
		Queries = Timings->Prepare( RenderPath, Scene, !TranslucentSurfaces.IsEmpty() );
	}
	const auto RecordView = [&]() { return bBuildGraph ? Graph.Record( Draw, OutMessage ) : Draw.TryRecord( RecordStandard ); };
	if ( !RecordView() )
	{
		if ( !Queries.SampleId )
		{
			return false;
		}
		// 計測命令ぶんだけ容量を超えた場合も、元の描画の可否を変えない。
		Timings->Cancel( Queries.SampleId );
		Queries = {};
		if ( !RecordView() )
		{
			return false;
		}
	}
	if ( OutMessage )
	{
		*OutMessage = FString();
	}
	return true;
}
