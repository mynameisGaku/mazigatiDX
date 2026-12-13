#include "Engine.h"

#include "Library/Core/Thread/GameThread.h"
#include "Library/Core/Interfaces/Job/IJobSystem.h"
#include "Library/Core/Interfaces/Platform/IPlatform.h"
#include "Library/Core/Interfaces/Profiler/IProfiler.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Profiler/ProfilerScope.h"
#include "Library/Core/Time/PlatformTime.h"
#include "Library/Core/Types/Utility.h"
#include "Library/Framework/Subsystem/AppSubsystem.h"
#include "Library/Framework/World/Runtime/WorldPlaySubsystem.h"
#include "Library/Platform/System/CommandLine.h"

DEFINE_LOG_CATEGORY_STATIC( LogEngine, Log )

namespace
{
	// 起動引数から方式を一度だけ読む。値なし・重複・未知の名前は起動エラーにする。
	bool ReadSceneRenderPath( TOptional<ESceneRenderPath>& OutPath, FString& OutError )
	{
		const FString Prefix = "--scene-render-path="; // 明示指定の値の直前まで。
		for ( const FString& Argument : NCommandLine::Split( NCommandLine::Get() ) )
		{
			if ( Argument != "--scene-render-path" && !Argument.StartsWith( Prefix ) )
			{
				continue;
			}
			if ( OutPath.IsSet() )
			{
				OutError = "Specify --scene-render-path only once.";
				return false;
			}
			const FString Name = Argument.Mid( Prefix.Len() ); // 方式の名前。引数だけの場合は空。
			ESceneRenderPath Parsed = ESceneRenderPath::Forward; // 名前を認識したときだけ採用する。
			if ( !NSceneRenderPath::TryParse( Name, Parsed ) )
			{
				OutError = FString::Printf( "Unknown --scene-render-path '%s'. Choose forward, forward+, deferred or deferred+.", *Name );
				return false;
			}
			OutPath = Parsed;
		}
		return true;
	}
}

CEngine* CEngine::RunningEngine = nullptr;

CEngine::~CEngine()
{
	if ( RunningEngine == this )
	{
		RunningEngine = nullptr;
	}
}

int32 CEngine::Run( TUniquePtr<CGameInstance> InGameInstance, const FWindowSettings& InStartupSettings )
{
	if ( RunningEngine != nullptr )
	{
		LOG( LogEngine, Error, "Another engine is already running." );
		return -1;
	}
	// エンジンを動かすスレッドが、ゲームスレッド
	NGameThread::Bind();
	if ( !InGameInstance )
	{
		LOG( LogEngine, Error, "Run called without a game instance." );
		return -1;
	}

	TOptional<ESceneRenderPath> RequestedScenePath; // 指定した場合だけゲームの既定方式を設定する。
	FString ScenePathError; // 誤った指定やバックエンドで使えない指定の理由。
	if ( !ReadSceneRenderPath( RequestedScenePath, ScenePathError ) )
	{
		LOG( LogEngine, Error, "%s", *ScenePathError );
		return -1;
	}

	RunningEngine = this;
	StartupSettings = InStartupSettings;

	LOG( LogEngine, Log, "Starting: game instance %s, window %dx%d (%s), vsync %s, max fps %d",
		 *InGameInstance->GetName(), StartupSettings.Width, StartupSettings.Height, WindowModeToString( StartupSettings.WindowMode ),
		 StartupSettings.bVSync ? "on" : "off", StartupSettings.MaxFPS );

	Subsystems.SetLabel( "App" );
	Subsystems.Initialize<CAppSubsystem>( *this );
	LOG( LogEngine, Log, "%d app subsystem(s) ready", Subsystems.GetAll().Num() );

	IPlatform* Platform = GetSubsystem<IPlatform>();
	if ( Platform == nullptr || !Platform->IsInitialized() )
	{
		LOG( LogEngine, Error, "No platform is available. Register a CAppSubsystem that implements IPlatform." );
		Subsystems.Deinitialize();
		RunningEngine = nullptr;
		return -1;
	}

	if ( RequestedScenePath.IsSet() )
	{
		if ( !InGameInstance->SetSceneRenderPath( RequestedScenePath, &ScenePathError ) )
		{
			LOG( LogEngine, Error, "Scene render path '%s' is unavailable: %s", NSceneRenderPath::GetName( RequestedScenePath.GetValue() ), *ScenePathError );
			Subsystems.Deinitialize();
			RunningEngine = nullptr;
			return -1;
		}
		LOG( LogEngine, Log, "Default scene render path: %s", NSceneRenderPath::GetName( RequestedScenePath.GetValue() ) );
	}

	// 無くてもよい（無ければ計測しない）
	IProfiler* Profiler = GetSubsystem<IProfiler>();
	if ( Profiler == nullptr )
	{
		LOG( LogEngine, Warning, "No profiler is available. Profiling is disabled." );
	}

	// --fixed-delta-time=<秒>: 経過時間を、実際の時間によらず毎フレーム同じ値にする（バックエンドを比べる撮影・検査用。無ければ、実際の時間）
	if ( const TOptional<FString> FixedDeltaTime = NCommandLine::GetValue( "fixed-delta-time" ); FixedDeltaTime.IsSet() )
	{
		TimeControl.SetFixedDeltaTime( static_cast<float32>( FixedDeltaTime.GetValue().ToFloat( 0.0 ) ) );
		LOG( LogEngine, Log, "Fixed delta time: %.6f s per frame (--fixed-delta-time)", TimeControl.GetFixedDeltaTime() );
	}

	GameInstance = MoveTemp( InGameInstance );
	GameInstance->Init( this );

	const int64 StartTick = NPlatformTime::GetTicks();
	const uint64 StartFrameCount = Platform->GetFrameCount();
	LOG( LogEngine, Log, "Main loop started" );

	for ( ;; )
	{
		// 前のフレームの計測を確定し、このフレームの記録を始める（Platform.BeginFrame も計測に含めるため最初に呼ぶ）
		if ( Profiler != nullptr )
		{
			Profiler->BeginFrame();
		}

		{
			PROFILE_SCOPE_OWNER( NProfileCategory::Engine, "Engine", "Platform.BeginFrame" );
			if ( !Platform->BeginFrame() )
			{
				break;
			}
		}
		const float32 DeltaTime = TimeControl.Apply( Platform->GetDeltaTime() );

		// ほかのスレッドから AsyncTask( EThreadType::Game, ... ) で頼まれた仕事を、更新の前に実行する
		{
			PROFILE_SCOPE_OWNER( NProfileCategory::Engine, "Engine", "GameThreadTasks" );
			NGameThread::RunPendingTasks();
		}

		{
			PROFILE_SCOPE_OWNER( NProfileCategory::Engine, "Engine", "AppSubsystems.PreUpdate" );
			Subsystems.Tick( DeltaTime, ETickGroup::PreUpdate );
		}
		{
			PROFILE_SCOPE_OWNER( NProfileCategory::Engine, "Engine", "GameInstance.Tick" );
			GameInstance->Tick( DeltaTime );
		}
		{
			PROFILE_SCOPE_OWNER( NProfileCategory::Engine, "Engine", "AppSubsystems.PostUpdate" );
			Subsystems.Tick( DeltaTime, ETickGroup::PostUpdate );
		}
		{
			PROFILE_SCOPE_OWNER( NProfileCategory::Engine, "Engine", "GameInstance.Draw" );
			GameInstance->Draw();
		}
		{
			PROFILE_SCOPE_OWNER( NProfileCategory::Engine, "Engine", "Platform.EndFrame" );
			Platform->EndFrame();
		}
	}

	const float64 ElapsedSeconds = NPlatformTime::TicksToMs( NPlatformTime::GetTicks() - StartTick ) / 1000.0;
	const uint64 NumFrames = Platform->GetFrameCount() - StartFrameCount;
	LOG( LogEngine, Log, "Main loop ended: %llu frame(s) in %.1f s (average %.1f FPS)", static_cast<unsigned long long>( NumFrames ),
		 ElapsedSeconds, ElapsedSeconds > 0.0 ? static_cast<float64>( NumFrames ) / ElapsedSeconds : 0.0 );

	// 残っている仕事は、ゲームとサブシステムを片付ける前に済ませる（仕事が使うものが、まだ生きているうちに）
	// ワーカーがゲームの状態へ結果を返し終わってから、ゲーム側の所有物を破棄する。
	IJobSystem* Jobs = Subsystems.Get<IJobSystem>();
	int32 NumLateTasks = 0;
	int32 NumReturnedTasks = 0;
	do
	{
		if ( Jobs )
		{
			Jobs->WaitIdle();
		}
		NumReturnedTasks = NGameThread::RunPendingTasks();
		NumLateTasks += NumReturnedTasks;
	}
	while ( NumReturnedTasks > 0 );
	if ( NumLateTasks > 0 )
	{
		LOG( LogEngine, Log, "Ran %d game thread task(s) left at the end of the main loop", NumLateTasks );
	}

	const auto* Play = GameInstance->GetSubsystem<CWorldPlaySubsystem>(); // 読み込めなかった起動はコマンドラインでも検出できる。
	const bool bFailed = Play && Play->HasFailed(); // ゲームの終了時に再生状態も破棄される。
	GameInstance->Term();
	GameInstance.Reset();

	Subsystems.Deinitialize();
	LOG( LogEngine, Log, "Stopped" );
	RunningEngine = nullptr;
	return bFailed ? -1 : 0;
}
