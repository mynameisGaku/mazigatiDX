// SPDX-License-Identifier: MIT
#include "ModelSceneRenderer.h"
#include "ModelSceneCommands.h"
#include "Timing/ModelSceneGpuTimings.h"
#include "Library/Core/Interfaces/Render/IRenderTextureResources.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Draw/DrawContext.h"

namespace
{
	// 理由を受け取る呼び出し元へ、失敗した操作を伝える。
	bool Fail( FString* OutMessage, const char* Reason )
	{
		if ( OutMessage ) { *OutMessage = Reason; }
		return false;
	}

	// 特殊材質は描画先と深度・ブレンドの契約を変えず、三次元のシェーダー描画だけを記録する。
	bool IsForwardOpaqueRange( const FDrawSpan& Span, int32 Start )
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
	if ( OutMessage ) { OutMessage->Reset(); }
	if ( Path > ESceneRenderPath::DeferredPlus ) { return Fail( OutMessage, "Unknown model scene render path." ); }
	const bool bDeferred = Path == ESceneRenderPath::Deferred || Path == ESceneRenderPath::DeferredPlus; // 面を記録してから光を当てる方式。
	const bool bClustered = Path == ESceneRenderPath::ForwardPlus || Path == ESceneRenderPath::DeferredPlus; // GPU で区画別の光を絞る方式。
	auto* Resources = GetAppSubsystem<IRenderTextureResources>(); // 描画先の対応状況を一度だけ問い合わせる窓口。
	FRenderTargetCapabilities Caps; // 実行中のバックエンドが公開している形式と枚数。
	if ( !Resources || !Resources->GetRenderTargetCapabilities( Caps ) ) { return Fail( OutMessage, "The active backend cannot report render target capabilities for a model scene." ); }
	if ( !Caps.bRGBA16FRenderTarget ) { return Fail( OutMessage, "A model scene requires an RGBA16F color target." ); }
	if ( bClustered && !Caps.bRGBA8RenderTarget ) { return Fail( OutMessage, "Clustered lighting requires an RGBA8 light-list target." ); }
	if ( bDeferred && ( Caps.MaxColorTargets < CGBuffer::NumTargets || !Caps.bRGBA8RenderTarget || !Caps.bR32FloatRenderTarget ) ) { return Fail( OutMessage, "Deferred model rendering requires four simultaneous targets with RGBA8, RGBA16F and R32Float support." ); }
	return true;
}

bool CModelSceneRenderer::Initialize( CAssetSubsystem& Assets, const FString& Name, ESceneRenderPath Path, const FCameraViewport& Viewport, FString* OutMessage )
{
	if ( !IsInGameThread() ) { return Fail( OutMessage, "Model scene resources must be initialized on the game thread." ); }
	if ( Name.IsEmpty() || !Viewport.IsValid() || Viewport.Width > FRenderTargetDesc::MaxSize || Viewport.Height > FRenderTargetDesc::MaxSize ) { return Fail( OutMessage, "A model scene needs a view name and a valid target size." ); }
	if ( !CheckSupport( Path, OutMessage ) ) { return false; }
	const bool bDeferred = Path == ESceneRenderPath::Deferred || Path == ESceneRenderPath::DeferredPlus; // 面を記録してから光を当てる方式。
	const bool bClustered = Path == ESceneRenderPath::ForwardPlus || Path == ESceneRenderPath::DeferredPlus; // GPUで区画別の光を絞る方式。

	CModelSceneRenderer Prepared; // 全資源の準備に成功してから入れ替える。
	const bool bModelsReady = bDeferred ? Prepared.Models.Initialize( OutMessage ) : Prepared.Models.InitializeVertex( OutMessage ); // Forward は照明側の画素シェーダーを使う。
	if ( !bModelsReady || !Prepared.Lighting.Initialize( Assets, Name + ".ModelLights", Viewport, bClustered, bDeferred, OutMessage ) ) { return false; }
	if ( bDeferred && !Prepared.GBuffer.Create( Assets, Name + ".ModelGBuffer", Viewport.Width, Viewport.Height ) ) { return Fail( OutMessage, "Could not allocate the model scene G-buffer." ); }
	FRenderTargetDesc Desc; // 完成画像は四方式で同じ HDR 形式を使う。
	Desc.Width = Viewport.Width;
	Desc.Height = Viewport.Height;
	Desc.Format = ERenderTargetFormat::Float16;
	Desc.bAlpha = true;
	Desc.bDepth = !bDeferred;
	Prepared.Color = Assets.CreateRenderTarget( Name + ".ModelColor", Desc );
	if ( !Prepared.Color ) { return Fail( OutMessage, "Could not allocate the model scene color target." ); }
	Prepared.RenderPath = Path;
	*this = MoveTemp( Prepared );
	if ( OutMessage ) { *OutMessage = FString(); }
	return true;
}

bool CModelSceneRenderer::RecordModels( FDrawContext& Draw, const CModelSceneCommands& Scene, bool bTranslucent ) const
{
	if ( bTranslucent )
	{
		Draw.Blend( EDrawBlend::Alpha );
		Draw.Depth( FDepthState::ReadOnly() ); // 両方式の半透明面は、不透明な通常材質と特殊材質の深度で遮る。
	}
	else { Draw.Depth( FDepthState::Normal() ); }
	Draw.Culling( EDrawCulling::None );
	Draw.Filter( EDrawFilter::Bilinear );
	Draw.TextureAddress( EDrawTextureAddress::Clamp );
	const FShaderHandle Solid = Lighting.GetForwardPixel( false, bTranslucent ); // Deferred の不透明面は既定の G-buffer 出力を使う。
	const FShaderHandle Textured = Lighting.GetForwardPixel( true, bTranslucent ); // 拡散画像を持つ材質用。
	const FShaderHandle Masked = Lighting.GetForwardPixel( true, bTranslucent, true ); // 個体の透明度にかかわらず同じ材質の穴を開ける。
	const auto& Ranges = bTranslucent ? Scene.GetTranslucentRanges() : Scene.GetOpaqueRanges(); // 不透明面は元の順、半透明面は配置をまたいで遠い順。
	for ( const auto& Range : Ranges )
	{
		const int32 Index = Range.ModelIndex; // 形状・変換・個体不透明度はすべて同じ配置から取る。
		const auto& Mesh = Scene.GetMesh( Index ); // このフレームで固定した全段の形状。
		const auto& World = Scene.GetWorld( Index ); // 範囲中心の計算と同じ配置。
		const float32 Opacity = Scene.GetOpacity( Index ); // 合成材質に一度だけ掛ける係数。
		if ( Range.SectionIndex == INDEX_NONE )
		{
			if ( !Models.Record( Draw, Mesh, World, Scene.GetCamera(), Scene.GetViewport(), Solid, Textured, 0, Opacity, Masked ) ) { return false; }
		}
		else if ( !Models.RecordSection( Draw, Mesh, World, Scene.GetCamera(), Scene.GetViewport(), Scene.GetLevel( Index ), Range.SectionIndex, Solid, Textured, 0, Opacity, Masked ) ) { return false; }
	}
	return true;
}

bool CModelSceneRenderer::Record( FDrawContext& Draw, const CModelSceneCommands& Scene, FColor32 Background, FString* OutMessage, CModelSceneGpuTimings* Timings, bool bCompositeToOutput, const ModelSceneForwardOpaquePass& ForwardOpaque ) const
{
	if ( !Color || Scene.GetNumModels() == 0 ) { return Fail( OutMessage, "Initialize the renderer and capture a model scene before recording." ); }
	const FCameraViewport& Viewport = Scene.GetViewport(); // カメラによる描画と全画面照明は同じ解像度で記録する。
	if ( Viewport.Width != Color->GetDesc().Width || Viewport.Height != Color->GetDesc().Height ) { return Fail( OutMessage, "The captured view size differs from the model scene target." ); }
	if ( Scene.GetLights().Num() > CModelSceneLighting::MaxLights ) { return Fail( OutMessage, "A model scene supports at most 254 active lights, including directional lights." ); }
	FModelSceneGpuTimingQueries Queries = Timings && IsInGameThread() ? Timings->Prepare( RenderPath, Scene ) : FModelSceneGpuTimingQueries(); // 通常描画とワーカー記録では問い合わせを作らない。
	// 各時計は同じ描画先の中で閉じる。GPUの対応や取得結果に通常の描画は依存しない。
	const auto Timed = [&]( FGpuTimestampHandle Query, auto&& RecordPass )
	{
		if ( !Query.IsValid() ) { return RecordPass(); }
		return Draw.BeginGpuTimestamp( Query ) && RecordPass() && Draw.EndGpuTimestamp( Query );
	};
	const auto RecordOpaque = [&]() { return Timed( Queries.Opaque, [&]() { return RecordModels( Draw, Scene, false ); } ); }; // クリアや描画先の切り替えを除いた不透明個体の記録。
	const auto RecordView = [&]() // 途中で失敗したときは描画先の切り替えやクリアも含めて戻す。
	{
		Draw.Blend( EDrawBlend::Opaque );
		const auto& Lights = Scene.GetLights(); // 方向光を含む、このビューで共有する照明。
		if ( !Lighting.RecordLights( Draw, Scene.GetCamera(), Lights.GetData(), Lights.Num(), Scene.GetAmbient(), Queries.LightList ) ) { return Fail( OutMessage, "Invalid model scene lights, camera or light count." ); }
		if ( GBuffer.IsValid() )
		{
			if ( !GBuffer.BeginGeometryPass( Draw ) || !RecordOpaque() ) { return Fail( OutMessage, "Could not record model geometry into the G-buffer." ); }
			GBuffer.EndGeometryPass( Draw );
		}
		const bool bColorReady = GBuffer.IsValid() ? Draw.PushTargetWithDepth( Color, GBuffer.GetTarget( EGBufferTarget::Albedo ), Background ) : Draw.PushTarget( Color ); // 方式が違っても不透明面の深度を合成へ渡す。
		if ( !bColorReady ) { return Fail( OutMessage, "Invalid model scene color or depth target." ); }
		if ( GBuffer.IsValid() )
		{
			Draw.Depth( FDepthState::Disabled() );
			if ( !Timed( Queries.DeferredLighting, [&]() { return Lighting.RecordDeferred( Draw, GBuffer, Scene.GetCamera() ); } ) ) { return Fail( OutMessage, "Could not record deferred lighting." ); }
		}
		else
		{
			Draw.Clear( Background );
			Draw.ClearDepth();
			if ( !RecordOpaque() ) { return Fail( OutMessage, "Could not record forward model geometry." ); }
		}
		if ( ForwardOpaque )
		{
			Draw.Depth( FDepthState::Normal() );
			Draw.Culling( EDrawCulling::None );
			Draw.Filter( EDrawFilter::Bilinear );
			Draw.TextureAddress( EDrawTextureAddress::Clamp );
			const int32 Start = Draw.GetNumWords(); // コールバックが加えた命令だけを検査する。
			if ( !ForwardOpaque( Draw, Scene.GetCamera(), Viewport ) || !IsForwardOpaqueRange( Draw.GetCommands(), Start ) ) { return Fail( OutMessage, "Could not record the forward-only opaque material pass." ); }
			Draw.Filter( EDrawFilter::Nearest );
		}
		if ( !Scene.GetTranslucentRanges().IsEmpty() )
		{
			// 特殊材質が上書きした定数・テクスチャを戻す。生成済みのライト一覧は再計算しない。
			if ( ForwardOpaque && !Lighting.RecordLights( Draw, Scene.GetCamera(), Lights.GetData(), Lights.Num(), Scene.GetAmbient(), {}, false ) ) { return Fail( OutMessage, "Could not restore lighting for translucent materials." ); }
			if ( !Timed( Queries.Translucency, [&]() { return RecordModels( Draw, Scene, true ); } ) ) { return Fail( OutMessage, "Could not record translucent model geometry." ); }
			Draw.Blend( EDrawBlend::Opaque );
			Draw.Depth( FDepthState::Normal() );
			if ( GBuffer.IsValid() ) { Draw.Filter( EDrawFilter::Nearest ); }
		}
		Draw.StopUsingVertexShader();
		Draw.StopUsingPixelShader();
		Draw.StopUsingShaderTexture( 4 ); // 次のパスが再びこの画像へ一覧を書けるようにする。
		Draw.PopTarget();
		if ( bCompositeToOutput )
		{
			const int32 BeforeImage = Draw.GetNumWords(); // 貼り付けに失敗したときもパス全体を戻す。
			Draw.Image( 0.0f, 0.0f, Color );
			if ( Draw.GetNumWords() == BeforeImage ) { return Fail( OutMessage, "Could not record the model scene image." ); }
		}
		return true;
	};
	if ( !Draw.TryRecord( RecordView ) )
	{
		if ( !Queries.SampleId ) { return false; }
		// 計測命令ぶんだけ容量を超えた場合も、元の描画の可否を変えない。
		Timings->Cancel( Queries.SampleId );
		Queries = {};
		if ( !Draw.TryRecord( RecordView ) ) { return false; }
	}
	if ( OutMessage ) { *OutMessage = FString(); }
	return true;
}
