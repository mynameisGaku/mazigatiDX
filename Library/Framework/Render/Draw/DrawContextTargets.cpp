#include "DrawContext.h"

#include <cstdarg>

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Types/CString.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/Render/Draw/DrawModelFramePoseData.h"

bool FDrawContextTargets::BeginGpuTimestamp( FGpuTimestampHandle Query )
{
	if ( !Query.IsValid() )
	{
		return false;
	}
	Push( EDrawCommand::BeginGpuTimestamp, 0, Query );
	return true;
}

bool FDrawContextTargets::EndGpuTimestamp( FGpuTimestampHandle Query )
{
	if ( !Query.IsValid() )
	{
		return false;
	}
	Push( EDrawCommand::EndGpuTimestamp, 0, Query );
	return true;
}

bool FDrawContextTargets::PushTarget( FImageHandle Target )
{
	if ( !Target.IsValid() )
	{
		return false;
	}
	FDrawTargetData Data;
	Data.Handle = Target.Value;
	Push( EDrawCommand::PushTarget, 0, Data );
	return true;
}

bool FDrawContextTargets::PushTargetWithBloom( FImageHandle Target, const FSceneBloom& Bloom )
{
	if ( !Target.IsValid() || !Bloom.IsValid() )
	{
		return false;
	}
	const FDrawTargetWithBloomData Data{ Target.Value, Bloom.bEnabled ? 1 : 0, Bloom.Intensity, Bloom.Threshold }; // 後からゲームが変更しても描画スレッドには影響しない。
	Push( EDrawCommand::PushTarget, FDrawTargetWithBloomData::Flag, Data );
	return true;
}

bool FDrawContextTargets::PushTargetWithExposure( FImageHandle Target, const FSceneExposure& Exposure, uint32 ViewId, const FSceneBloom* Bloom )
{
	if ( !Target.IsValid() || !Exposure.IsValid() || ( Bloom && !Bloom->IsValid() ) )
	{
		return false;
	}
	const uint8 Flags = FDrawTargetWithExposureData::Flag | ( Bloom ? FDrawTargetWithBloomData::Flag : 0 ); // ブルームを上書きする場合だけ印を追加する。
	const FDrawTargetWithBloomData Color{ Target.Value, Bloom && Bloom->bEnabled ? 1 : 0, Bloom ? Bloom->Intensity : 0.0f, Bloom ? Bloom->Threshold : 0.0f }; // 描画スレッドへポインターを持ち越さない。
	const FDrawTargetWithExposureData Data{ Color, ViewId, static_cast<uint32>( Exposure.Mode ), Exposure.Ev, Exposure.AutoMinEv, Exposure.AutoMaxEv, Exposure.AutoKey, Exposure.AutoSpeed, Exposure.AutoLowPercent, Exposure.AutoHighPercent, Exposure.AutoSpeedUp, Exposure.AutoSpeedDown }; // この表示の設定一式。
	if ( Exposure.MeteringMask.IsWhite() )
	{
		Push( EDrawCommand::PushTarget, Flags, Data );
	}
	else
	{
		// 画像への参照を残さず、記録時の重みだけを命令の末尾へ複写する。
		struct FMaskedTarget
		{
			FDrawTargetWithExposureData Header; // 固定部分。
			FSceneMeteringMask Mask; // 表示中の視点の測光分布。
		};
		static_assert( sizeof( FMaskedTarget ) == sizeof( Data ) + sizeof( FSceneMeteringMask ) );
		Push( EDrawCommand::PushTarget, Flags | FDrawTargetWithExposureData::MaskFlag, FMaskedTarget{ Data, Exposure.MeteringMask } );
	}
	return true;
}

bool FDrawContextTargets::PushTargetWithDepth( FImageHandle Target, FImageHandle DepthOwner, TOptional<FColor32> ClearColor )
{
	if ( !Target.IsValid() || !DepthOwner.IsValid() || Target.Value == DepthOwner.Value )
	{
		return false;
	}
	const FDrawTargetWithDepthData Data{ Target.Value, DepthOwner.Value, ClearColor.IsSet() ? ClearColor.GetValue().ToRGBA() : 0u, ClearColor.IsSet() ? 1 : 0 }; // 二つの描画先の資源を実行時に解決する。
	Push( EDrawCommand::PushTarget, FDrawTargetWithDepthData::Flag, Data );
	return true;
}

void FDrawContextTargets::PopTarget()
{
	const FDrawPopTargetData Data;
	Push( EDrawCommand::PopTarget, 0, Data );
}

void FDrawContextTargets::Clear( const FColor32& Color )
{
	FDrawClearData Data;
	Data.R = Color.r;
	Data.G = Color.g;
	Data.B = Color.b;
	Data.A = Color.a;
	Push( EDrawCommand::Clear, 0, Data );
}

void FDrawContextTargets::CopyScreen( int32 X0, int32 Y0, int32 X1, int32 Y1, FImageHandle Dest )
{
	if ( !Dest.IsValid() || X1 <= X0 || Y1 <= Y0 || !AllDrawable( static_cast<float32>( X0 ), static_cast<float32>( Y0 ), static_cast<float32>( X1 ), static_cast<float32>( Y1 ) ) )
	{
		return;
	}
	FDrawCopyScreenData Data;
	Data.X0 = X0;
	Data.Y0 = Y0;
	Data.X1 = X1;
	Data.Y1 = Y1;
	Data.Handle = Dest.Value;
	Push( EDrawCommand::CopyScreen, 0, Data );
}

bool FDrawContextTargets::ApplyFilter( FImageHandle Target, const FGraphFilter& Filter )
{
	return PushImageFilter( Target, Target, Filter, false, false, 0, 0, 0, 0, 0, 0 );
}

bool FDrawContextTargets::ApplyFilter( FImageHandle Source, FImageHandle Dest, const FGraphFilter& Filter, bool bAlphaBlend )
{
	return PushImageFilter( Source, Dest, Filter, bAlphaBlend, false, 0, 0, 0, 0, 0, 0 );
}

bool FDrawContextTargets::ApplyFilterRect( FImageHandle Source, int32 SrcX, int32 SrcY, int32 SrcW, int32 SrcH, FImageHandle Dest, int32 DestX, int32 DestY, const FGraphFilter& Filter, bool bAlphaBlend )
{
	return PushImageFilter( Source, Dest, Filter, bAlphaBlend, true, SrcX, SrcY, SrcW, SrcH, DestX, DestY );
}

bool FDrawContextTargets::BlendImages( FImageHandle Base, FImageHandle Overlay, FImageHandle Dest, const FGraphBlend& Mode )
{
	if ( !Base.IsValid() || !Overlay.IsValid() || !Dest.IsValid() || !Mode.IsValid() )
	{
		return false;
	}
	FDrawImageBlendData Data;
	Data.Base = Base.Value;
	Data.Blend = Overlay.Value;
	Data.Dest = Dest.Value;
	Data.Type = static_cast<int32>( Mode.Type );
	Data.Ratio = NMath::Clamp( Mode.Ratio, 0, 255 );
	Data.Premultiplied = Mode.bPremultiplied ? 1 : 0;
	for ( int32 Index = 0; Index < 4; ++Index )
	{
		Data.Select[Index] = static_cast<int32>( Mode.Select[Index] );
	}
	Push( EDrawCommand::ImageBlend, 0, Data );
	return true;
}

bool FDrawContextTargets::PushMask( FImageHandle Mask, EDrawMaskChannel Channel, bool bInvert )
{
	if ( !Mask.IsValid() || !IsInEnumRange( static_cast<int32>( Channel ), static_cast<int32>( EDrawMaskChannel::Blue ) ) )
	{
		return false;
	}
	FDrawMaskData Data;
	Data.Handle = Mask.Value;
	Data.Channel = static_cast<int32>( Channel );
	Data.Invert = bInvert ? 1 : 0;
	Push( EDrawCommand::PushMask, 0, Data );
	return true;
}

void FDrawContextTargets::PopMask()
{
	const FDrawPopMaskData Data;
	Push( EDrawCommand::PopMask, 0, Data );
}

