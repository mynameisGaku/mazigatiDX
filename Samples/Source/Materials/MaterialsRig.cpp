#include "MaterialsRig.h"

#include "Library/Core/Interfaces/Input/IInput.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Platform/System/CommandLine.h"

namespace
{
	// 注視点（庭の中心。地面から少し上）
	const FVector3 OrbitTarget( 0.0f, 2.0f, 0.0f );

	// ひとりで回る速さ（ラジアン / 秒）と、マウス 1 ピクセルの回転
	constexpr float32 AutoOrbitSpeed = 0.08f;
	constexpr float32 MouseRadiansPerPixel = 0.008f;

	// 距離の範囲と、ホイールでの変わり方
	constexpr float32 MinDistance = 10.0f;
	constexpr float32 MaxDistance = 60.0f;
	constexpr float32 WheelZoomRate = 0.9f;

	// 縦の回転の範囲（地面の下・真上の手前で止める）
	constexpr float32 MinPitch = 0.08f;
	constexpr float32 MaxPitch = 1.4f;

	// 縦の視野角（ラジアン）と、映す奥行きの範囲
	constexpr float32 FovY = 0.8f;
	constexpr float32 NearDistance = 0.5f;
	constexpr float32 FarDistance = 200.0f;

	bool IsInside( int32 X, int32 Y, int32 Left, int32 Top, int32 Width, int32 Height )
	{
		return X >= Left && X < Left + Width && Y >= Top && Y < Top + Height;
	}
}

CMaterialsRig::CMaterialsRig( const TSharedPtr<FMaterialsDemoState>& InState )
	: State( InState )
{
	UpdateCamera();
}

void CMaterialsRig::UpdateCamera()
{
	if ( !State.IsValid() )
	{
		return;
	}
	const FVector3 Direction( NMath::Sin( Yaw ) * NMath::Cos( Pitch ), NMath::Sin( Pitch ), -NMath::Cos( Yaw ) * NMath::Cos( Pitch ) );
	FCamera Camera = FCamera::MakePerspective( OrbitTarget + Direction * Distance, OrbitTarget, FovY );
	static const bool bRustCloseup = NCommandLine::HasFlag( "materials-rust-closeup" ); // 表面の粒子を拡大して確認する。
	if ( bRustCloseup )
	{
		Camera = FCamera::MakePerspective( FVector3( 11.0f, 2.0f, -9.6f ), FVector3( 9.8f, 1.0f, -6.5f ), FovY );
	}
	// キャンディ塗装の球を中心に、横の角度だけを変えて反射を撮り比べる。
	static const TOptional<FString> GlossyView = NCommandLine::GetValue( "materials-glossy-view" );
	if ( GlossyView.IsSet() )
	{
		const float32 Angle = static_cast<float32>( GlossyView.GetValue().ToFloat( 0.0 ) ); // ラジアンで指定する横の角度。
		const FVector3 Target( 3.3f, 1.0f, -9.6f ); // キャンディ塗装の球の中心。
		const FVector3 Offset( 5.0f * NMath::Sin( Angle ), 1.2f, -5.0f * NMath::Cos( Angle ) ); // 球を囲む撮影位置。
		Camera = FCamera::MakePerspective( Target + Offset, Target, FovY );
	}
	Camera.Near = NearDistance;
	Camera.Far = FarDistance;
	State->Camera = Camera;
}

void CMaterialsRig::HandleKeys()
{
	const IInput* Input = GetAppSubsystem<IInput>();
	if ( Input == nullptr )
	{
		return;
	}
	const EKey PassKeys[FMaterialsDemoState::NumPostPasses] = { EKey::Num1, EKey::Num2, EKey::Num3 };
	for ( int32 Index = 0; Index < FMaterialsDemoState::NumPostPasses && Index < State->PostStack.Num(); ++Index )
	{
		if ( Input->IsKeyPressed( PassKeys[Index] ) )
		{
			State->PostStack.GetEntry( Index ).bEnabled = !State->PostStack.GetEntry( Index ).bEnabled;
		}
	}
	if ( Input->IsKeyPressed( EKey::Num4 ) )
	{
		State->bTimeRunning = !State->bTimeRunning;
	}
	if ( State->HdrDisplay )
	{
		// 露出は 1/4 段、彩度は 0.1 ずつ変える。
		if ( Input->IsKeyPressed( EKey::Q ) )
		{
			State->HdrExposure.Ev = NMath::Max( State->HdrExposure.Ev - 0.25f, -4.0f );
		}
		if ( Input->IsKeyPressed( EKey::E ) )
		{
			State->HdrExposure.Ev = NMath::Min( State->HdrExposure.Ev + 0.25f, 4.0f );
		}
		if ( Input->IsKeyPressed( EKey::J ) )
		{
			State->HdrSaturation = NMath::Max( State->HdrSaturation - 0.1f, 0.0f );
		}
		if ( Input->IsKeyPressed( EKey::K ) )
		{
			State->HdrSaturation = NMath::Min( State->HdrSaturation + 0.1f, 2.0f );
		}
		if ( Input->IsKeyPressed( EKey::B ) )
		{
			State->HdrBloom.bEnabled = !State->HdrBloom.bEnabled;
		}
		if ( Input->IsKeyPressed( EKey::F ) && State->HdrDisplay->CanAntialias() )
		{
			State->bHdrFxaa = !State->bHdrFxaa;
		}
		if ( Input->IsKeyPressed( EKey::A ) && State->HdrDisplay->CanAdaptExposure() )
		{
			State->HdrExposure.Mode = State->HdrExposure.Mode == ESceneExposureMode::Auto ? ESceneExposureMode::Fixed : ESceneExposureMode::Auto;
		}
	}
}

void CMaterialsRig::Tick( float32 DeltaTime )
{
	if ( !State.IsValid() )
	{
		return;
	}
	static const TOptional<FString> FixedTime = NCommandLine::GetValue( "materials-fixed-time" ); // 比較撮影では姿勢と視点を固定する。
	if ( FixedTime.IsSet() )
	{
		State->Time = static_cast<float32>( FixedTime.GetValue().ToFloat( 0.0 ) );
		bAutoOrbit = false;
	}
	else if ( State->bTimeRunning )
	{
		State->Time += DeltaTime;
	}

	const IInput* Input = GetAppSubsystem<IInput>();
	bool bTouched = false;
	State->bButtonHovered = false;
	State->bButtonPressed = false;
	if ( Input != nullptr )
	{
		const FMouseState& Mouse = Input->GetMouseState();
		// ボタンの上でのドラッグは、カメラを回さずに、ボタンを押す
		const bool bOverButton = IsInside( Mouse.X, Mouse.Y, FMaterialsDemoState::ButtonLeft, FMaterialsDemoState::ButtonTop, FMaterialsDemoState::ButtonWidth, FMaterialsDemoState::ButtonHeight );
		State->bButtonHovered = bOverButton;
		State->bButtonPressed = bOverButton && Input->IsMouseButtonDown( EMouseButton::Left );
		if ( !bOverButton && Input->IsMouseButtonDown( EMouseButton::Left ) && ( Mouse.DeltaX != 0 || Mouse.DeltaY != 0 ) )
		{
			Yaw += static_cast<float32>( Mouse.DeltaX ) * MouseRadiansPerPixel;
			Pitch = NMath::Clamp( Pitch + static_cast<float32>( Mouse.DeltaY ) * MouseRadiansPerPixel, MinPitch, MaxPitch );
			bTouched = true;
		}
		if ( Mouse.WheelY != 0.0f )
		{
			Distance = NMath::Clamp( Distance * NMath::Pow( WheelZoomRate, Mouse.WheelY ), MinDistance, MaxDistance );
			bTouched = true;
		}
		if ( Input->IsKeyPressed( EKey::R ) )
		{
			bAutoOrbit = true;
			bTouched = false;
		}
	}
	if ( bTouched )
	{
		bAutoOrbit = false;
	}
	if ( bAutoOrbit )
	{
		Yaw += AutoOrbitSpeed * DeltaTime;
	}

	HandleKeys();
	// 記録側へは値だけを渡し、露出の履歴画像は GPU で更新する。
	const bool bAutoExposure = State->HdrExposure.Mode == ESceneExposureMode::Auto;
	State->bResetHdrExposure = bAutoExposure && !bWasAutoExposure;
	State->HdrDeltaSeconds = DeltaTime;
	bWasAutoExposure = bAutoExposure;
	UpdateCamera();
}
