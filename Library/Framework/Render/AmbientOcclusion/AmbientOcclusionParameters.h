// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/Render/Camera/Camera.h"

//=============================================================================
// 環境遮蔽（画面の中の、周りの物に遮られて、環境光が届きにくい所）の、計算シェーダーに渡す定数と、その作り方。
//   画面の空間だけで求める（G-buffer の奥行きと法線から）。値は「可視率」: 1 = 遮られない、0 = 完全に遮られる。
//   定数の並びは、計算シェーダー（EngineContent/AmbientOcclusion）の cbuffer と、そのまま同じ（256 バイトの倍数に詰めて、定数バッファへ置く）。
//   純粋な計算で、GPU を使わない（検査は、公式の実装と、全ての値を比べる）。
//=============================================================================

// 使う人が決める設定（既定は、メートルの単位の場面で、よく合う値）
struct FAmbientOcclusionSettings
{
	// 遮蔽を調べる、世界の半径（場面の単位。正の値）
	float32 Radius = 1.5f;
	// 画面の高さに対する、調べる半径の上限の比（0 より大きく 1 以下。遠くても大きすぎる範囲を調べない）
	float32 MaxScreenRadiusRatio = 0.2f;
	// 調べる画像の段の偏り（負の値ほど細かい段を読む。細かいほど正確で、遅い）
	float32 MipBias = -4.0f;
	// 傾いた面の補正の上限（1 以上）
	float32 MaxSlopeCompensation = 4.0f;
	// 裏向きの面を遮蔽として数える境目（0〜1）と、その強さの上乗せ（0 以上）
	float32 BackfaceThreshold = 0.5f;
	float32 BackfaceBoost = 0.0f;
	// ぼかし（奥行き・法線が近い画素だけを混ぜる）の、奥行き・法線の敏感さ（大きいほど、境目で混ぜない。正の値）
	float32 FilterDepthSensitivity = 512.0f;
	float32 FilterNormalSensitivity = 128.0f;
	// ノイズの種（同じ種なら、同じ模様になる）
	uint32 Seed = 23;

	// 値が使えるか（有限・範囲の中）
	bool IsValid() const;
};

// 前処理（奥行きと法線を、段ごとの 1 枚の画像へ詰める）の定数（32 バイト）
struct FAmbientOcclusionPrepassConstants
{
	uint32 PackedResolution = 0; // 幅 | ( 高さ << 16 )
	float32 DepthScale = 0.0f;
	float32 DepthOffset = 0.0f;
	uint32 Seed = 0;
	uint32 MipCount = 0;
	uint32 Padding[3] = {};
};

// 主処理（遮蔽を求める）の定数（80 バイト）
struct FAmbientOcclusionMainConstants
{
	uint32 PackedResolution = 0;
	uint32 Seed = 0;
	float32 NormalBias = 0.0f;
	float32 Radius = 0.0f;
	float32 Unproject[4] = {};
	float32 Projection[4] = {};
	float32 MaxApparentCircleRadiusCoefficient = 0.0f;
	float32 MipBias = 0.0f;
	float32 InverseMaxSlopeCompensation = 0.0f;
	float32 BackfaceThreshold = 0.0f;
	float32 BackfaceBoost = 0.0f;
	uint32 Padding[3] = {};
};

// ぼかしの定数（12 バイト）
struct FAmbientOcclusionFilterConstants
{
	uint32 PackedResolution = 0;
	float32 DepthSensitivity = 0.0f;
	float32 NormalSensitivity = 0.0f;
};

// 最後に、可視率を RGBA の画像へ広げる計算の定数（16 バイト）
struct FAmbientOcclusionExpandConstants
{
	uint32 Width = 0;
	uint32 Height = 0;
	uint32 Padding[2] = {};
};

static_assert( sizeof( FAmbientOcclusionPrepassConstants ) == 32, "the prepass constants are placed into a shader constant buffer as they are" );
static_assert( sizeof( FAmbientOcclusionMainConstants ) == 80, "the main constants are placed into a shader constant buffer as they are" );
static_assert( sizeof( FAmbientOcclusionFilterConstants ) == 12, "the filter constants are placed into a shader constant buffer as they are" );
static_assert( sizeof( FAmbientOcclusionExpandConstants ) == 16, "the expand constants are placed into a shader constant buffer as they are" );

// 3 つの計算に渡す定数の組
struct FAmbientOcclusionConstants
{
	FAmbientOcclusionPrepassConstants Prepass;
	FAmbientOcclusionMainConstants Main;
	FAmbientOcclusionFilterConstants Filter;
};

namespace NAmbientOcclusion
{
	// 画像の 1 辺の長さの範囲（定数に、幅と高さを 16 ビットずつ詰める）
	constexpr int32 MinSize = 8;
	constexpr int32 MaxSize = 16384;

	// 前処理が作る段の数の上限
	constexpr int32 MaxMips = 8;

	// 大きさに合う段の数（短い辺の log2 の切り捨てを、1〜MaxMips に収める）。大きさが範囲の外なら 0
	int32 GetMipCount( int32 Width, int32 Height );

	// カメラと画面の大きさから、定数を作る。使えなければ false で、Out は変えない
	//   使えないもの: 正射影・レンズのずらし（ScreenOffset が 0 でない）・使えないカメラ・範囲の外の大きさ・段の数・設定
	//   フレームワークのカメラは、前が +Z の左手系で、遮蔽の計算は、前が -Z の右手系なので、シェーダーに渡す法線は Z を反転する（EngineContent/Shaders/AmbientOcclusion/OcclusionInputs.hlsl）
	//   奥行きは、遮蔽の計算の規約（透視射影のデバイス深度。近い面 0・遠い面 1）で渡し、定数の奥行きの目盛りは、その逆変換（Near / Far から）
	bool MakeConstants( const FCamera& Camera, const FCameraViewport& Viewport, const FAmbientOcclusionSettings& Settings, int32 MipCount, FAmbientOcclusionConstants& Out );

	// 検査と記録の両方が使う、定数の同一判定（レンズ・設定が変わったら、定数バッファを作り直す）
	bool AreConstantsEqual( const FAmbientOcclusionConstants& A, const FAmbientOcclusionConstants& B );
}
