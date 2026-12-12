// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Framework/Object/GameObject.h"

struct FWorldSampleState;

//=============================================================================
// CWorldSampleView
//   中庭を描く: 空 → カメラ → ライト → ワールドの置き物のメッシュ（FMeshRenderer）とコードのアクター → 粒子のエフェクト。
//   置き物の絵（ECS が自動で描くもの）は、自動描画を切って（bAutoDraw = false）、ここで、カメラの中で記録する。
//   表示用の文字やコイン数は、後処理が終わったあとに CWorldSampleHud が重ねる。
//=============================================================================
class CWorldSampleView : public CGameObject
{
public:
	explicit CWorldSampleView( const TSharedPtr<FWorldSampleState>& InState );

	void Tick( float32 DeltaTime ) override;
	void Draw( FDrawContext& CommandList ) override;

private:
	// 置き物とアクターの描画を、呼び出し元のカメラと照明で記録する。
	void RecordLitObjects( FDrawContext& CommandList );

	TSharedPtr<FWorldSampleState> State; // この場面のカメラと照明、描画対象。
};
