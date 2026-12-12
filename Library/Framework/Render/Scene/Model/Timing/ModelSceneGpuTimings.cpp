// SPDX-License-Identifier: MIT
#include "ModelSceneGpuTimings.h"
#include "Library/Core/Interfaces/Render/IGpuTimestampResources.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneCommands.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneSurfaceDraw.h"
#include "Library/Framework/Render/State/Lighting.h"

CModelSceneGpuTimings::~CModelSceneGpuTimings()
{
	Reset();
}

bool CModelSceneGpuTimings::Initialize( IGpuTimestampResources* InResources )
{
	if ( !IsInGameThread() )
	{
		return false;
	}
	Reset();
	FGpuTimestampCapabilities Caps; // 未対応・デバイス喪失時は描画の計測だけを省く。
	if ( !InResources || !InResources->GetGpuTimestampCapabilities( Caps ) || !Caps.bSupported || Caps.FrequencyHz == 0 || Caps.MaxActiveQueries == 0 )
	{
		return false;
	}
	Resources = InResources;
	return true;
}

void CModelSceneGpuTimings::Release( FPendingSample& Sample )
{
	const auto& Q = Sample.Queries; // この登録元で一回だけ発行した番号。
	const FGpuTimestampHandle Handles[] = { Q.LightList, Q.Opaque, Q.DeferredLighting, Q.Translucency }; // 取得できた番号だけを返す。
	for ( FGpuTimestampHandle Handle : Handles )
	{
		if ( Handle.IsValid() )
		{
			Resources->ReleaseGpuTimestampQuery( Handle );
		}
	}
	Sample = {};
}

void CModelSceneGpuTimings::Reset()
{
	if ( !IsInGameThread() )
	{
		return;
	}
	if ( Resources )
	{
		for ( auto& Sample : Pending )
		{
			Release( Sample );
		}
	}
	Resources = nullptr;
	Latest = {};
	DroppedSamples = 0;
}

FModelSceneGpuTimingQueries CModelSceneGpuTimings::Prepare( ESceneRenderPath Path, const CModelSceneCommands& Scene, bool bExtraTranslucent )
{
	if ( !IsInGameThread() || !Resources || !Scene.IsValid() || Path > ESceneRenderPath::DeferredPlus )
	{
		return {};
	}
	++Sequence;
	Poll();
	const bool bClustered = Path == ESceneRenderPath::ForwardPlus || Path == ESceneRenderPath::DeferredPlus; // 区画一覧を実際に作る方式。
	const bool bDeferred = Path == ESceneRenderPath::Deferred || Path == ESceneRenderPath::DeferredPlus; // G-buffer を全画面で照らす方式。
	const bool bTranslucent = bExtraTranslucent || !Scene.GetTranslucentRanges().IsEmpty(); // 個体が不透明でも、選択段に半透明材質があれば合成区間を測る。
	bool bOpaque = !Scene.GetOpaqueRanges().IsEmpty(); // 全スロットを標準材質へ置き換えた個体も計測する。
	if ( !bOpaque )
	{
		for ( const auto& Surface : Scene.GetBoundSurfaces() )
		{
			if ( Surface.bStandardModel && Surface.Class != ESceneDrawClass::Translucent )
			{
				bOpaque = true;
				break;
			}
		}
	}
	if ( !bClustered && !bDeferred && !bTranslucent && !bOpaque )
	{
		return {};
	}
	for ( auto& Sample : Pending )
	{
		if ( Sample.Queries.SampleId != 0 )
		{
			continue;
		}
		auto& Q = Sample.Queries; // この記録に固有の問い合わせだけを割り当てる。
		Q.SampleId = Sequence;
		const auto Acquire = [&]( bool bNeeded, FGpuTimestampHandle& Out )
		{
			if ( !bNeeded )
			{
				return true;
			}
			Out = Resources->CreateGpuTimestampQuery();
			return Out.IsValid();
		};
		if ( !Acquire( bClustered, Q.LightList ) || !Acquire( bOpaque, Q.Opaque ) || !Acquire( bDeferred, Q.DeferredLighting ) || !Acquire( bTranslucent, Q.Translucency ) )
		{
			Release( Sample );
			break;
		}
		Sample.Result.SampleId = Q.SampleId;
		Sample.Result.Path = Path;
		Sample.Result.NumLights = Scene.GetLights().Num();
		for ( const FLight& Light : Scene.GetLights() )
		{
			if ( Light.Type != EDrawLightType::Directional )
			{
				++Sample.Result.NumLocalLights;
			}
		}
		return Q;
	}
	++DroppedSamples;
	return {};
}

void CModelSceneGpuTimings::Cancel( uint64 SampleId )
{
	if ( !IsInGameThread() || SampleId == 0 )
	{
		return;
	}
	for ( auto& Sample : Pending )
	{
		if ( Sample.Queries.SampleId == SampleId )
		{
			Release( Sample );
			return;
		}
	}
}

void CModelSceneGpuTimings::Poll()
{
	if ( !IsInGameThread() || !Resources )
	{
		return;
	}
	for ( auto& Sample : Pending )
	{
		const auto& Q = Sample.Queries; // まだ一つの結果になっていない問い合わせ。
		if ( Q.SampleId == 0 )
		{
			continue;
		}
		bool bFailed = false; // GPU が無効な番号または不正な計測値を返した。
		const auto Read = [&]( FGpuTimestampHandle Handle, float64& Out )
		{
			if ( !Handle.IsValid() || Out >= 0.0 )
			{
				return true;
			}
			bool bReady = false; // 未提出や GPU 実行中なら次の回収へ持ち越す。
			if ( !Resources->IsGpuTimestampReady( Handle, bReady ) )
			{
				bFailed = true;
				return false;
			}
			if ( !bReady )
			{
				return false;
			}
			FGpuTimestampResult Result; // このキューの周波数を使ってミリ秒に直した値。
			if ( !Resources->GetGpuTimestampResult( Handle, Result ) || Result.FrequencyHz == 0 || !NMath::IsFinite( Result.ElapsedMs ) || Result.ElapsedMs < 0.0 || Result.EndTicks < Result.BeginTicks )
			{
				bFailed = true;
				return false;
			}
			Out = Result.ElapsedMs;
			return true;
		};
		auto& R = Sample.Result; // 完了した区間の値を保持し、次回の再照会を省く。
		if ( Read( Q.LightList, R.LightListMs ) && Read( Q.Opaque, R.OpaqueMs ) && Read( Q.DeferredLighting, R.DeferredLightingMs ) && Read( Q.Translucency, R.TranslucencyMs ) )
		{
			if ( R.SampleId > Latest.SampleId )
			{
				Latest = R;
			}
			Release( Sample );
		}
		else if ( bFailed || Sequence - Q.SampleId >= 32 )
		{
			// 未提出・途中破棄の番号も有限回で解放する。遅れて実行されても新しい計測と混ざらない。
			++DroppedSamples;
			Release( Sample );
		}
	}
}
