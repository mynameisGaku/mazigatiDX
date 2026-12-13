#include "GameInstance.h"

#include "Library/Core/Interfaces/Render/IStaticModelSource.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneRenderer.h"
#include "Library/Core/Profiler/ProfilerScope.h"
#include "Library/Framework/Subsystem/GameInstanceSubsystem.h"
#include "Library/Framework/World/Runtime/WorldPlaySubsystem.h"

DEFINE_LOG_CATEGORY_STATIC( LogGameInstance, Log )

bool CGameInstance::SetSceneRenderPath( TOptional<ESceneRenderPath> Path, FString* OutError )
{
	if ( !IsInGameThread() )
	{
		if ( OutError )
		{
			*OutError = "A scene render path must be changed on the game thread.";
		}
		return false;
	}
	if ( Path.IsSet() )
	{
		if ( !GetAppSubsystem<IStaticModelSource>() )
		{
			if ( OutError )
			{
				*OutError = "The active backend cannot provide static models for this scene render path.";
			}
			return false;
		}
		if ( !CModelSceneRenderer::CheckSupport( Path.GetValue(), OutError ) )
		{
			return false;
		}
	}
	SceneRenderPath = Path;
	if ( OutError )
	{
		OutError->Reset();
	}
	return true;
}

void CGameInstance::Init( CEngine* InEngine )
{
	Engine = InEngine;
	LOG( LogGameInstance, Log, "Init: %s", *GetName() );

	Subsystems.SetLabel( "GameInstance" );
	Subsystems.Initialize<CGameInstanceSubsystem>( *this );
	LOG( LogGameInstance, Log, "%d game instance subsystem(s) ready", Subsystems.GetAll().Num() );

	OnInit();
}

void CGameInstance::Tick( float32 DeltaTime )
{
	auto* Play = GetSubsystem<CWorldPlaySubsystem>(); // 再生中も Live Coding などは一時停止の対象外。
	const bool bAdvance = !Play || Play->BeginFrame( DeltaTime ); // 経過時間がゼロでも進むゲーム処理を止める。
	{
		PROFILE_SCOPE_OWNER( NProfileCategory::GameInstance, "GameInstance", "Subsystems.PreUpdate" );
		Subsystems.Tick( DeltaTime, ETickGroup::PreUpdate );
	}
	if ( bAdvance )
	{
		{
			PROFILE_SCOPE_OWNER( NProfileCategory::GameInstance, "GameInstance", "OnTick" );
			OnTick( DeltaTime );
		}
		{
			PROFILE_SCOPE_OWNER( NProfileCategory::GameInstance, "GameInstance", "SceneManager.Tick" );
			SceneManager.Tick( DeltaTime );
		}
		if ( Play )
		{
			Play->EndFrame();
		}
	}
	{
		PROFILE_SCOPE_OWNER( NProfileCategory::GameInstance, "GameInstance", "Subsystems.PostUpdate" );
		Subsystems.Tick( DeltaTime, ETickGroup::PostUpdate );
	}
}

void CGameInstance::Draw()
{
	{
		PROFILE_SCOPE_OWNER( NProfileCategory::GameInstance, "GameInstance", "SceneManager.Draw" );
		SceneManager.Draw();
	}
	{
		PROFILE_SCOPE_OWNER( NProfileCategory::GameInstance, "GameInstance", "OnDraw" );
		OnDraw();
	}
}

void CGameInstance::Term()
{
	// シーンの OnExit からゲームインスタンスのサブシステムを使えるよう、シーンを先に終了する
	LOG( LogGameInstance, Log, "Term: %s", *GetName() );
	SceneManager.Shutdown();
	OnTerm();
	Subsystems.Deinitialize();
	Engine = nullptr;
}

#pragma region VirtualDefaults

// 仮想関数は vtable 経由で呼ばれインライン展開できないので、ヘッダーではなくここで定義する

void CGameInstance::OnInit()
{
}

void CGameInstance::OnTick( float32 DeltaTime )
{
}

void CGameInstance::OnDraw()
{
}

void CGameInstance::OnTerm()
{
}

#pragma endregion
