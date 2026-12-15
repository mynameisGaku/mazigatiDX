// SPDX-License-Identifier: MIT
#include "WorldReflectionCapture.h"

#include "Library/Core/Interfaces/Platform/IPlatform.h"
#include "Library/Core/Interfaces/Render/IRenderTextureResources.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Gpu/Shader.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Draw/DrawScopes.h"
#include "MazigatiEngineShaderSources.generated.h"

namespace
{
	constexpr int32 FaceSize = 128; // 一面の幅と高さ。
	constexpr int32 Columns = 3; // 横に並べる面の数。
	constexpr int32 Rows = CWorldReflectionCapture::FaceCount / Columns; // 縦に並べる面の数。

	// 反射を読むシェーダーと同じ順序で、隣の面と端の方向が重なる画角にする。
	FCamera MakeFaceCamera( const FVector3& Origin, float32 FarPlane, int32 Index )
	{
		static const FVector3 Directions[] = { FVector3::Right, -FVector3::Right, FVector3::Up, -FVector3::Up, FVector3::Forward, -FVector3::Forward }; // +X、-X、+Y、-Y、+Z、-Z。
		FCamera Camera = FCamera::MakePerspective( Origin, Origin + Directions[Index], NMath::PI * 0.5f ); // 正方形の投影面に水平・垂直とも九十度を収める。
		Camera.Up = Index == 2 ? -FVector3::Forward : Index == 3 ? FVector3::Forward : FVector3::Up;
		Camera.Near = NMath::Min( 0.01f, FarPlane * 0.01f );
		Camera.Far = FarPlane;
		return Camera;
	}
}

void CWorldReflectionCapture::AssignOrigins( TArrayView<const FVector3> Origins )
{
	bool Used[MaxProbes] = {}; // 対応先を確定した撮影枠。
	bool Taken[MaxProbes] = {}; // 枠に割り当てた今回の位置。
	// まず全体で距離が最小の組を取る。同じ位置が残っている枠を、別の物体の移動で奪わない。
	for ( int32 Pair = 0; Pair < Origins.Num(); ++Pair )
	{
		int32 BestSlot = INDEX_NONE; // 前回まで使っていた枠。
		int32 BestOrigin = INDEX_NONE; // その枠に最も近い今回の位置。
		float32 BestDistance = 0.0f; // 比較には距離の二乗を使う。
		for ( int32 Slot = 0; Slot < MaxProbes; ++Slot )
		{
			if ( Used[Slot] || !Probes[Slot].bActive )
			{
				continue;
			}
			for ( int32 Index = 0; Index < Origins.Num(); ++Index )
			{
				const float32 Distance = ( Origins[Index] - Probes[Slot].Requested ).LengthSquared(); // 前フレームからの移動量。
				if ( !Taken[Index] && ( BestSlot == INDEX_NONE || Distance < BestDistance ) )
				{
					BestSlot = Slot;
					BestOrigin = Index;
					BestDistance = Distance;
				}
			}
		}
		if ( BestSlot == INDEX_NONE )
		{
			break;
		}
		Probes[BestSlot].Requested = Origins[BestOrigin];
		Used[BestSlot] = true;
		Taken[BestOrigin] = true;
	}
	// 外れた枠の画像は再利用のため確保だけ残し、古い場所の反射としては参照させない。
	for ( int32 Slot = 0; Slot < MaxProbes; ++Slot )
	{
		if ( Used[Slot] )
		{
			continue;
		}
		auto& Probe = Probes[Slot]; // 未使用の枠か、今回対象から外れた枠。
		Probe.bReady = false;
		Probe.bActive = false;
		Probe.LastAttempt = 0;
		for ( int32 Index = 0; Index < Origins.Num(); ++Index )
		{
			if ( !Taken[Index] )
			{
				Probe.Requested = Origins[Index];
				Probe.bActive = true;
				Taken[Index] = true;
				break;
			}
		}
	}
}

void CWorldReflectionCapture::Update( FDrawContext& Draw, CAssetSubsystem& Assets, const CRenderTarget& View, TArrayView<const FVector3> Origins, float32 FarPlane, float32 Time, uint32 Revision, const TCallable<bool( FFace& )>& DrawScene )
{
	if ( !IsInGameThread() || Origins.Num() > MaxProbes || !NMath::IsFinite( FarPlane ) || FarPlane <= 0.0f || !NMath::IsFinite( Time ) )
	{
		return;
	}
	for ( const auto& Origin : Origins )
	{
		if ( !NMath::IsFinite( Origin.x ) || !NMath::IsFinite( Origin.y ) || !NMath::IsFinite( Origin.z ) )
		{
			return;
		}
	}
	if ( ViewPath != View.GetPath() )
	{
		ViewPath = View.GetPath();
		for ( auto& Face : Faces )
		{
			Face.Reset();
		}
		ReflectionLayer.Reset();
		FaceCapture = {};
		for ( auto& Probe : Probes )
		{
			Probe = {};
		}
	}
	AssignOrigins( Origins );
	const auto* Platform = GetAppSubsystem<IPlatform>(); // ゲームの時刻が止まっていても、未撮影の枠は順に準備する。
	const uint64 Frame = Platform ? Platform->GetFrameCount() + 1 : LastUpdateFrame + 1; // 画面なしの記録は一回の呼び出しを一フレームとする。
	if ( !DrawScene || Frame == LastUpdateFrame )
	{
		return;
	}
	constexpr float32 UpdateInterval = 0.2f; // 位置が固定された物体の周囲も毎秒五回まで更新する。
	constexpr float32 MoveThreshold = 0.01f; // ごく小さな移動で連続して撮り直すことを避ける。
	int32 Selected = INDEX_NONE; // 最後に撮影を試みてから最も長く待っている枠。
	for ( int32 Slot = 0; Slot < MaxProbes; ++Slot )
	{
		const auto& Probe = Probes[Slot]; // カメラの向きや移動には依存しない。
		if ( !Probe.bActive || ( Selected != INDEX_NONE && Probe.LastAttempt >= Probes[Selected].LastAttempt ) )
		{
			continue;
		}
		if ( !Probe.bReady || Probe.Revision != Revision || Probe.FarPlane != FarPlane || Time < Probe.Time || Time - Probe.Time >= UpdateInterval || ( Probe.Requested - Probe.Origin ).LengthSquared() >= MoveThreshold * MoveThreshold )
		{
			Selected = Slot;
		}
	}
	if ( Selected == INDEX_NONE )
	{
		return;
	}
	auto& Probe = Probes[Selected]; // 失敗時も残りの枠に順番を回す。
	LastUpdateFrame = Frame;
	Probe.LastAttempt = Frame;
	if ( !Prepare( Assets, Selected ) || &View == Faces[0].Get() || &View == Probe.Atlas.Get() || &View == Probe.LayeredAtlas.Get() || !Record( Draw, Assets, Probe, FarPlane, DrawScene ) )
	{
		return;
	}
	Probe.Origin = Probe.Requested;
	Probe.Time = Time;
	Probe.Revision = Revision;
	Probe.FarPlane = FarPlane;
	Probe.bReady = true;
}

TSharedPtr<CRenderTarget> CWorldReflectionCapture::FindNearest( const FVector3& Origin, FVector3& OutOrigin ) const
{
	const FProbe* Nearest = nullptr; // 未撮影の場所でも近くの完成済みの画像を使う。
	float32 BestDistance = 0.0f; // 位置補正には要求した位置ではなく画像が撮られた位置を返す。
	for ( const auto& Probe : Probes )
	{
		if ( !Probe.bActive || !Probe.bReady )
		{
			continue;
		}
		const float32 Distance = ( Probe.Origin - Origin ).LengthSquared(); // 撮影位置からの距離の二乗。
		if ( !Nearest || Distance < BestDistance )
		{
			Nearest = &Probe;
			BestDistance = Distance;
		}
	}
	OutOrigin = Nearest ? Nearest->Origin : FVector3::Zero;
	return Nearest ? ( Nearest->bLayered ? Nearest->LayeredAtlas : Nearest->Atlas ) : nullptr;
}

bool CWorldReflectionCapture::Prepare( CAssetSubsystem& Assets, int32 Slot )
{
	auto& Face = Faces[0]; // 全方向でガラスがなければ一枚だけで済む。
	auto& Atlas = Probes[Slot].Atlas; // 同じ画面でも撮影場所ごとに画像を分ける。
	if ( Face && Atlas && CopyPixel )
	{
		return true;
	}
	const FString Name = ViewPath + ".WorldReflection"; // 撮影用の色と深度だけ全枠で共有する。
	FRenderTargetDesc Desc; // 一つの面を通常のワールドと同じ形式で描く。
	if ( !Face || !CopyPixel )
	{
		auto* Resources = GetAppSubsystem<IRenderTextureResources>(); // 実行中の描画先で使える色形式を調べる。
		FRenderTargetCapabilities Caps; // 標準表示では撮影した色を線形に戻す。
		if ( !Resources || !Resources->GetRenderTargetCapabilities( Caps ) || !Caps.bRGBA8RenderTarget || !Caps.bRGBA16FRenderTarget )
		{
			return false;
		}
		if ( !Face )
		{
			Desc.Width = FaceSize;
			Desc.Height = FaceSize;
			Desc.Format = ERenderTargetFormat::Color8;
			Desc.bDepth = Caps.bReadableDepthD32;
			Face = Assets.CreateRenderTarget( Name + ".Face", Desc );
			if ( !Face && Desc.bDepth )
			{
				Desc.bDepth = false;
				Face = Assets.CreateRenderTarget( Name + ".Face", Desc );
			}
			if ( !Face )
			{
				return false;
			}
		}
		const bool bWithDepth = Caps.bReadableDepthD32 && Face->GetDesc().bDepth; // 専用深度がなければ描画実装の内部深度で撮る。
		if ( !CopyPixel || bReadDepth != bWithDepth )
		{
			bReadDepth = bWithDepth;
			if ( bReadDepth )
			{
				CopyPixel = CShader::Compile( EShaderStage::Pixel, NEngineShaderSources::Material_WorldReflectionCapture, Caps.bSceneLinear3D ? "CopyFaceDepthSRGB" : "CopyFaceDepth" );
			}
			if ( !bReadDepth || !CopyPixel )
			{
				bReadDepth = false;
				CopyPixel = CShader::Compile( EShaderStage::Pixel, NEngineShaderSources::Material_WorldReflectionCapture, Caps.bSceneLinear3D ? "CopyFaceSRGB" : "CopyFace" );
			}
			if ( !CopyPixel )
			{
				return false;
			}
		}
	}
	Desc.Width = FaceSize * Columns;
	Desc.Height = FaceSize * Rows;
	Desc.bDepth = false;
	Desc.bAlpha = true;
	Desc.Format = ERenderTargetFormat::Float16;
	Atlas = Assets.CreateRenderTarget( Name + FString::Printf( ".Atlas.%d", Slot ), Desc );
	return Atlas.IsValid();
}

bool CWorldReflectionCapture::BeginLayers( FDrawContext& Draw, CAssetSubsystem& Assets, FProbe& Probe )
{
	// 二枚目が映る地点だけに透過、反射、背景との差を用意する。固定した背景はこの間書き換えない。
	const auto& Desc = Probe.Atlas->GetDesc(); // 元の六面の色形式と大きさ。
	if ( !Probe.LayeredAtlas )
	{
		auto Layers = Desc; // 上二段は透過光と反射光、最下段は背景との差とガラスの有無。
		Layers.Height *= 3;
		Probe.LayeredAtlas = Assets.CreateRenderTarget( Probe.Atlas->GetPath() + ".Layers", Layers );
	}
	if ( !ReflectionLayer )
	{
		auto Surface = Desc; // 深度は撮影元の面から借りる。
		Surface.Width = FaceSize;
		Surface.Height = FaceSize;
		ReflectionLayer = Assets.CreateRenderTarget( ViewPath + ".WorldReflection.Surface", Surface );
	}
	if ( !InitializeLayers || !SplitLayers )
	{
		auto* Resources = GetAppSubsystem<IRenderTextureResources>(); // 撮影した色の変換は単層と同じ設定を使う。
		FRenderTargetCapabilities Caps; // 標準表示の色だけ線形に戻す。
		if ( !Resources || !Resources->GetRenderTargetCapabilities( Caps ) )
		{
			return false;
		}
		InitializeLayers = CShader::Compile( EShaderStage::Pixel, NEngineShaderSources::Material_WorldReflectionCapture, "InitializeLayers" );
		SplitLayers = CShader::Compile( EShaderStage::Pixel, NEngineShaderSources::Material_WorldReflectionCapture, Caps.bSceneLinear3D ? "SplitLayersSRGB" : "SplitLayers" );
	}
	if ( !Probe.LayeredAtlas || !ReflectionLayer || !InitializeLayers || !SplitLayers || !Draw.PushTarget( Probe.LayeredAtlas ) )
	{
		return false;
	}
	Draw.Clear( FColor32( 0, 0, 0, 0 ) );
	Draw.Blend( EDrawBlend::Opaque );
	Draw.Depth( FDepthState::Disabled() );
	Draw.Culling( EDrawCulling::None );
	const bool bCopied = Draw.ShaderTexture( 0, Probe.Atlas ) && Draw.UsePixelShader( InitializeLayers ) && Draw.ShaderRect( 0, 0, FaceSize * Columns, FaceSize * Rows ); // 反射のない方向には背景だけを残す。
	Draw.StopUsingShaderTexture( 0 );
	Draw.StopUsingPixelShader();
	Draw.PopTarget();
	return bCopied;
}

bool CWorldReflectionCapture::CopyFace( FDrawContext& Draw, const FFace& Source, const TSharedPtr<CRenderTarget>& Atlas ) const
{
	if ( !Draw.PushTarget( Atlas ) )
	{
		return false;
	}
	Draw.Blend( EDrawBlend::Opaque );
	Draw.Depth( FDepthState::Disabled() );
	Draw.Culling( EDrawCulling::None );
	const float32 X = static_cast<float32>( Source.Index % Columns * FaceSize ); // 転送先の左端。
	const float32 Y = static_cast<float32>( Source.Index / Columns * FaceSize ); // 転送先の上端。
	const FVector4 Planes( Source.Camera.Near, Source.Camera.Far, Source.LinearColor ? 1.0f : 0.0f, 0.0f ); // 投影前の距離を復元するための面の位置。
	const auto Image = Source.Target.GetImageHandle(); // 色と深度の取得先は同じ面。
	const bool bDepthBound = !bReadDepth || ( Draw.ShaderTargetDepth( 1, Image ) && Draw.ShaderConstants( EShaderStage::Pixel, 4, Planes ) ); // 専用深度がない場合は色だけを写す。
	const bool bLayered = Source.ReflectionLayer != nullptr; // 二度目は同じ位置から見た二つの距離を分ける。
	const bool bReady = !bLayered || ( Draw.ShaderTexture( 2, Source.Background ) && Draw.ShaderTexture( 3, Source.ReflectionLayer->GetImageHandle() ) && Draw.ShaderTexture( 4, Source.LinearColor ? Source.LinearColor->GetImageHandle() : Image ) ); // 元の深度と反射だけの色。
	bool bCopied = bDepthBound && bReady && Draw.ShaderTexture( 0, Image ) && Draw.UsePixelShader( bLayered ? SplitLayers : CopyPixel ) && Draw.ShaderRect( X, Y, FaceSize, FaceSize ); // 一度目は背景、二度目は透過光。
	if ( bLayered )
	{
		bCopied = bCopied && Draw.ShaderRect( X, Y + Rows * FaceSize, FaceSize, FaceSize );
		bCopied = bCopied && Draw.ShaderRect( X, Y + 2 * Rows * FaceSize, FaceSize, FaceSize );
		Draw.StopUsingShaderTexture( 4 );
		Draw.StopUsingShaderTexture( 3 );
		Draw.StopUsingShaderTexture( 2 );
	}
	if ( bReadDepth )
	{
		Draw.StopUsingShaderTexture( 1 );
	}
	Draw.StopUsingShaderTexture( 0 );
	Draw.StopUsingPixelShader();
	Draw.PopTarget();
	return bCopied;
}

bool CWorldReflectionCapture::Record( FDrawContext& Draw, CAssetSubsystem& Assets, FProbe& Probe, float32 FarPlane, const TCallable<bool( FFace& )>& DrawScene )
{
	const FBlendState PreviousBlend = Draw.GetBlendState(); // 撮影は不透明面の終了後、次の材質を開始する前に行う。
	const EDrawCulling PreviousCulling = Draw.GetCulling(); // 画面への転送時だけ表裏の判定を外す。
	// 一面でも欠けたら、完成済みの画像の一部だけを書き換えないようにする。
	bool bLayered = false; // 六方向の記録が成功したときだけ参照先を切り替える。
	const auto RecordFaces = [&]()
	{
		int32 Pending[FaceCount] = {}; // 後でガラスを重ねる方向。配列の添字が保持中の描画先の番号になる。
		int32 Count = 0; // ガラスのない方向では描画先を次の方向にも使える。
		for ( int32 Index = 0; Index < FaceCount; ++Index )
		{
			auto& Face = Faces[Count]; // 待機中の面の色と深度を書き換えない。
			if ( !Face )
			{
				Face = Assets.CreateRenderTarget( ViewPath + FString::Printf( ".WorldReflection.Face.%d", Count ), Faces[0]->GetDesc() );
			}
			const FCamera Camera = MakeFaceCamera( Probe.Requested, FarPlane, Index ); // 同じ時点・同じ原点で方向だけを替える。
			if ( !Face || !Camera.IsValid() || !Draw.PushTarget( Face ) )
			{
				return false;
			}
			Draw.Clear( FColor32::Black );
			Draw.ClearDepth();
			Draw.Blend( EDrawBlend::Opaque );
			Draw.Depth( FDepthState::Disabled() );
			Draw.Culling( PreviousCulling );
			FFace Current{ Index, Camera, *Face, FaceCapture, {} }; // 一度目は他のガラスを含まない背景を集める。
			bool bDrawn = false; // 撮影失敗時も描画先と変換を元に戻す。
			{
				FWorldMatrixScope Transform( Draw, FMatrix4x4::Identity ); // 撮影した最後の物体の変換を外へ残さない。
				Draw.WorldMatrix( FMatrix4x4::Identity );
				bDrawn = DrawScene( Current );
			}
			Draw.PopTarget();
			if ( !bDrawn || !CopyFace( Draw, Current, Probe.Atlas ) )
			{
				return false;
			}
			if ( Current.bNeedsGlass )
			{
				Pending[Count++] = Index;
			}
		}
		if ( Count == 0 )
		{
			return true;
		}

		if ( !bReadDepth || !BeginLayers( Draw, Assets, Probe ) )
		{
			return false;
		}
		bLayered = true;
		for ( int32 Slot = 0; Slot < Count; ++Slot )
		{
			const int32 Index = Pending[Slot]; // 一度目と同じカメラと深度を使う。
			const FCamera Camera = MakeFaceCamera( Probe.Requested, FarPlane, Index ); // 視点を動かさずに半透明だけを重ねる。
			FFace Current{ Index, Camera, *Faces[Slot], FaceCapture, Probe.Atlas, ReflectionLayer.Get() }; // 屈折と二度目の反射には固定した背景を使う。
			if ( !Draw.PushTarget( Faces[Slot] ) )
			{
				return false;
			}
			Draw.Culling( PreviousCulling );
			bool bDrawn = false; // 書き戻す前に描画先を復元する。
			{
				FWorldMatrixScope Transform( Draw, FMatrix4x4::Identity ); // 直前の配置の姿勢を引き継がない。
				Draw.WorldMatrix( FMatrix4x4::Identity );
				bDrawn = DrawScene( Current );
			}
			Draw.PopTarget();
			if ( !bDrawn || !CopyFace( Draw, Current, Probe.LayeredAtlas ) )
			{
				return false;
			}
		}
		return true;
	};
	// 記録の取り消し時にも描画窓口が保持する合成状態を元に戻す。
	const auto RecordAndRestore = [&]()
	{
		const bool bComplete = RecordFaces(); // 途中まで記録した画像は採用しない。
		Draw.Culling( PreviousCulling );
		Draw.SetBlendState( PreviousBlend );
		Draw.Depth( FDepthState::Normal() );
		return bComplete;
	};
	if ( !Draw.TryRecord( RecordAndRestore ) )
	{
		return false;
	}
	Probe.bLayered = bLayered;
	return true;
}
