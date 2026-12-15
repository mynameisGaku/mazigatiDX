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
	constexpr int32 Rows = 2; // 縦に並べる面の数。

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

void CWorldReflectionCapture::Update( FDrawContext& Draw, CAssetSubsystem& Assets, const CRenderTarget& View, TArrayView<const FVector3> Origins, float32 FarPlane, float32 Time, uint32 Revision, const TCallable<bool( const FCamera&, int32 )>& DrawScene )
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
		Face.Reset();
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
	if ( !Prepare( Assets, Selected ) || &View == Face.Get() || &View == Probe.Atlas.Get() || !Record( Draw, Probe, FarPlane, DrawScene ) )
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
	return Nearest ? Nearest->Atlas : nullptr;
}

bool CWorldReflectionCapture::Prepare( CAssetSubsystem& Assets, int32 Slot )
{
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

bool CWorldReflectionCapture::Record( FDrawContext& Draw, const FProbe& Probe, float32 FarPlane, const TCallable<bool( const FCamera&, int32 )>& DrawScene ) const
{
	const FBlendState PreviousBlend = Draw.GetBlendState(); // 撮影は不透明面の終了後、次の材質を開始する前に行う。
	const EDrawCulling PreviousCulling = Draw.GetCulling(); // 画面への転送時だけ表裏の判定を外す。
	// 一面でも欠けたら、完成済みの画像の一部だけを書き換えないようにする。
	const auto RecordFaces = [&]()
	{
		for ( int32 Index = 0; Index < Columns * Rows; ++Index )
		{
			const FCamera Camera = MakeFaceCamera( Probe.Requested, FarPlane, Index ); // 同じ時点・同じ原点で方向だけを替える。
			if ( !Camera.IsValid() || !Draw.PushTarget( Face ) )
			{
				return false;
			}
			Draw.Clear( FColor32::Black );
			Draw.ClearDepth();
			Draw.Blend( EDrawBlend::Opaque );
			Draw.Depth( FDepthState::Disabled() );
			Draw.Culling( PreviousCulling );
			bool bDrawn = false; // 撮影失敗時も描画先と変換を元に戻す。
			{
				FWorldMatrixScope Transform( Draw, FMatrix4x4::Identity ); // 撮影した最後の物体の変換を外へ残さない。
				Draw.WorldMatrix( FMatrix4x4::Identity );
				bDrawn = DrawScene( Camera, FaceSize );
			}
			Draw.PopTarget();
			if ( !bDrawn || !Draw.PushTarget( Probe.Atlas ) )
			{
				return false;
			}
			Draw.Blend( EDrawBlend::Opaque );
			Draw.Depth( FDepthState::Disabled() );
			Draw.Culling( EDrawCulling::None );
			const float32 X = static_cast<float32>( Index % Columns * FaceSize ); // 転送先の左端。
			const float32 Y = static_cast<float32>( Index / Columns * FaceSize ); // 転送先の上端。
			const FVector4 Planes( Camera.Near, Camera.Far, 0.0f, 0.0f ); // 投影前の距離を復元するための面の位置。
			const bool bDepthBound = !bReadDepth || ( Draw.ShaderTargetDepth( 1, Face->GetImageHandle() ) && Draw.ShaderConstants( EShaderStage::Pixel, 4, Planes ) ); // 色とは別の専用深度を参照する。
			const bool bCopied = bDepthBound && Draw.ShaderTexture( 0, Face ) && Draw.UsePixelShader( CopyPixel ) && Draw.ShaderRect( X, Y, FaceSize, FaceSize ); // 一面を写してから撮影領域を再利用する。
			if ( bReadDepth )
			{
				Draw.StopUsingShaderTexture( 1 );
			}
			Draw.StopUsingShaderTexture( 0 );
			Draw.StopUsingPixelShader();
			Draw.PopTarget();
			if ( !bCopied )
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
	return Draw.TryRecord( RecordAndRestore );
}
