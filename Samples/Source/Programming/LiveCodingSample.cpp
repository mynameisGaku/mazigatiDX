// SPDX-License-Identifier: MIT
#include "LiveCodingSample.h"

#include "Library/Core/Interfaces/Input/IInput.h"
#include "Library/Core/Log/Log.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Draw/ImmediateDraw.h"
#include "Library/Math/Math.h"
#include "Library/Platform/System/CommandLine.h"
#include "Library/Platform/System/FileSystem.h"
#include "Library/Platform/System/ProjectPaths.h"
#include "Source/Catalog/SampleCatalog.h"

DEFINE_LOG_CATEGORY_STATIC( LogLiveCodingSample, Log )

namespace
{
	// サンプル一覧の「LiveCoding」。配布版でもビルドなしで軌道を観察できる。
	const TSampleRegistrar<CLiveCodingSample> Registrar( FSampleInfo { "LiveCoding", "Live Coding: orbital motion", "Edit Source/LiveCoding/GameModule.cpp and press Ctrl+Alt+F11 to update both orbits without losing time.", 100 } );

	// 数値が壊れている場合や毎秒 10 周を超える場合は直前の速度を維持する。
	bool IsValidSpin( float32 Speed )
	{
		return NMath::IsFinite( Speed ) && NMath::Abs( Speed ) <= 3600.0f;
	}
}

void CLiveCodingSample::OnEnter()
{
	LiveFrame.PlanetSpeed = 45.0f;
	LiveFrame.MoonSpeed = 180.0f;
	const FString Root = FProjectPaths::GetBuildProjectRoot(); // 実行ファイルが属する開発ツリー。作業フォルダーには依存しない。
	if ( !Root.IsEmpty() && !NCommandLine::HasFlag( "no-live-coding" ) && NFileSystem::FileExists( Root / "Samples/Source/LiveCoding/GameModule.cpp" ) )
	{
		ProjectRoot = Root / "Samples";
		if ( NCommandLine::HasFlag( "live-coding" ) || NCommandLine::HasFlag( "live-coding-watch" ) )
		{
			CompileModule();
		}
	}
}

void CLiveCodingSample::OnExit()
{
	LiveModule.Shutdown();
}

void CLiveCodingSample::CompileModule()
{
	if ( !ProjectRoot.IsEmpty() && !LiveModule.IsBuilding() )
	{
		bStartFailed = !LiveModule.Compile( ProjectRoot, NCommandLine::HasFlag( "live-coding-watch" ) );
	}
}

void CLiveCodingSample::OnSampleTick( float32 DeltaTime )
{
	const IInput* Input = GetAppSubsystem<IInput>(); // 画面のない検査では起動引数でビルドを開始する。
	if ( Input && Input->IsKeyPressed( EKey::F11 ) )
	{
		const bool bControl = Input->IsKeyDown( EKey::LeftControl ) || Input->IsKeyDown( EKey::RightControl ); // 左右両方に対応。
		const bool bAlt = Input->IsKeyDown( EKey::LeftAlt ) || Input->IsKeyDown( EKey::RightAlt ); // 左右両方に対応。
		if ( bControl && bAlt )
		{
			CompileModule();
		}
	}

	FGameModuleFrame Frame; // 値を検証するまで前回の結果と分けておく。
	Frame.DeltaSeconds = DeltaTime;
	const int32 PreviousGeneration = LiveModule.GetGeneration(); // 差し替え直後にだけログを残す。
	if ( LiveModule.Tick( Frame ) )
	{
		bInvalidFrame = !IsValidSpin( Frame.PlanetSpeed ) || !IsValidSpin( Frame.MoonSpeed ) || !NMath::IsFinite( Frame.ElapsedSeconds ) || Frame.ElapsedSeconds < 0.0;
		if ( !bInvalidFrame )
		{
			LiveFrame = Frame;
			if ( PreviousGeneration != LiveModule.GetGeneration() )
			{
				LOG( LogLiveCodingSample, Log, "Live game #%d: planet=%.1f moon=%.1f elapsed=%.3f", LiveModule.GetGeneration(), Frame.PlanetSpeed, Frame.MoonSpeed, Frame.ElapsedSeconds );
			}
		}
	}
	PlanetAngle = NMath::Fmod( PlanetAngle + LiveFrame.PlanetSpeed * DeltaTime, 360.0f );
	MoonAngle = NMath::Fmod( MoonAngle + LiveFrame.MoonSpeed * DeltaTime, 360.0f );
}

void CLiveCodingSample::OnSampleDraw( FImmediateDraw& Screen )
{
	const char* Status = ProjectRoot.IsEmpty() ? "Source unavailable" : "Ready"; // 専用 DLL は明示的に要求したときだけビルドする。
	if ( LiveModule.IsBuilding() )
	{
		Status = "Building";
	}
	else if ( bStartFailed || LiveModule.HasFailed() )
	{
		Status = LiveModule.IsLoaded() ? "Failed, previous active" : "Build failed";
	}
	else if ( LiveModule.IsLoaded() )
	{
		Status = bInvalidFrame ? "Invalid output" : "Active";
	}
	Screen.TextF( 16, 68, FColor32::White, "C++ #%d    %s    %.1f s", LiveModule.GetGeneration(), Status, LiveFrame.ElapsedSeconds );
	Screen.TextF( 16, 92, FColor32::Cyan, "Planet %.1f deg/s    Moon %.1f deg/s", LiveFrame.PlanetSpeed, LiveFrame.MoonSpeed );
	if ( !ProjectRoot.IsEmpty() )
	{
		Screen.Text( 16, 116, "Source/LiveCoding/GameModule.cpp    [Ctrl+Alt+F11] Compile", FColor32::Gray );
	}

	constexpr int32 CenterX = 640; // 太陽の中心。
	constexpr int32 CenterY = 396; // 見出しと重ならない高さ。
	constexpr int32 Radius = 205; // 惑星の軌道半径。
	constexpr int32 MoonRadius = 65; // 月の軌道半径。
	const float32 Planet = NMath::ToRadians( PlanetAngle ); // 太陽を原点とする角度。
	const float32 Moon = NMath::ToRadians( PlanetAngle + MoonAngle ); // 親の回転を月にも反映する。
	const int32 X = CenterX + NMath::RoundToInt( Radius * NMath::Cos( Planet ) ); // 惑星の中心の横位置。
	const int32 Y = CenterY - NMath::RoundToInt( Radius * NMath::Sin( Planet ) ); // 数学の上向きを画面の下向きに変換する。
	Screen.Circle( CenterX, CenterY, Radius, FColor32( 45, 75, 105 ), false );
	Screen.Circle( CenterX, CenterY, 40, FColor32( 255, 165, 55 ) );
	Screen.Circle( CenterX, CenterY, 34, FColor32( 255, 211, 96 ) );
	Screen.Circle( X, Y, MoonRadius, FColor32( 75, 101, 138 ), false );
	Screen.Circle( X, Y, 19, FColor32( 57, 167, 246 ) );
	Screen.Circle( X + NMath::RoundToInt( MoonRadius * NMath::Cos( Moon ) ), Y - NMath::RoundToInt( MoonRadius * NMath::Sin( Moon ) ), 8, FColor32::White );
}
