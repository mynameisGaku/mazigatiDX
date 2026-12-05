// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Render/BufferResourceHandle.h"
#include "Library/Core/Render/ComputePipelineHandle.h"
#include "Library/Core/Render/TextureResourceHandle.h"
#include "Library/Framework/Asset/Gpu/Shader.h"
#include "Library/Framework/Asset/Texture/ComputeTexture.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Render/AmbientOcclusion/AmbientOcclusionParameters.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Deferred/GBuffer.h"

class CAssetSubsystem;
class FDrawContext;

//=============================================================================
// CAmbientOcclusion
//   画面の空間の環境遮蔽。Deferred の G-buffer（奥行き・法線）から、画素ごとの「可視率」（1 = 遮られない、0 = 完全に遮られる）を求める。
//   計算シェーダー（FDrawContext::Dispatch）で動くので、計算を持つ実装（DX12）だけで使える。DxLib など持たない実装では、Create が false を返す
//   （そのときは、可視率 1 として扱えばよい: 遮蔽なしと同じ絵になる）。
//
//   Record の中身（すべて 1 回の記録）:
//     ① 描画: G-buffer の奥行きと法線を、遮蔽の計算の規約（デバイス深度・手前向きの法線）の 2 枚の画像へ直す（フレームワークのカメラは前が +Z）
//     ② 計算: 前処理（奥行きと法線を、段ごとの 1 枚へ詰める）→ 主処理（遮蔽を求める）→ ぼかし → RGBA の画像へ広げる
//   できた画像（GetTexture。R = G = B = 可視率、A = 1）は、ふつうの画像として、あとの描画（ライティング）が読める。
//   環境光だけに掛けること（直接光・自分で光る色・UI には掛けない）。
//
//   CAmbientOcclusion Occlusion;
//   Occlusion.Create( *Assets, "scene-ao", 1280, 640 );            // 作る（画面の大きさ。変わったら、もう一度）
//   Occlusion.Record( CommandList, GBuffer, Camera );              // ジオメトリのパスのあと、ライティングの前に（描画先を切り替えている最中は避ける）
//   CommandList.ShaderTexture( 5, Occlusion.GetTexture() );        // ライティングのシェーダーが読む
//
//   使えないカメラ（正射影・レンズのずらし）のときは、Record が false を返す（画像は、前のまま）。
//=============================================================================
class CAmbientOcclusion
{
public:
	// 入力の変換のシェーダーの定数バッファのスロット（HLSL の cbOcclusionInputs : register( b4 ) と同じ）
	static constexpr int32 InputsConstantSlot = 4;

	CAmbientOcclusion() = default;
	CAmbientOcclusion( const CAmbientOcclusion& ) = delete;
	CAmbientOcclusion& operator=( const CAmbientOcclusion& ) = delete;
	~CAmbientOcclusion();

	// 作る: シェーダー・資源・画像。計算を持たない実装・必要な画像形式が無い・ファイルが読めない・大きさが範囲の外のときは、理由をログに出して false（何も持たない）。
	// 作り直すときは、前のものを手放す。ゲームスレッドだけ
	bool Create( CAssetSubsystem& Assets, const FString& Name, int32 Width, int32 Height );

	// 手放す（GPU の資源も。まだ実行中の処理は、終わるまで残る）
	void Release();

	// 作れているか
	bool IsValid() const { return bValid; }

	// 設定。次の Record から効く（遮蔽の定数を作り直す）。使えない値のときは、何もせず false
	bool SetSettings( const FAmbientOcclusionSettings& InSettings );
	const FAmbientOcclusionSettings& GetSettings() const { return Settings; }

	// 遮蔽を求める描画と計算を、FDrawContext に記録する。G-buffer は、作ったときと同じ大きさ。使えないカメラ・失敗は false（画像は、前のまま）
	bool Record( FDrawContext& CommandList, const CGBuffer& GBuffer, const FCamera& Camera );

	// できた画像（RGBA8）。作れていなければ、空の参照
	const TSharedPtr<CComputeTexture>& GetTexture() const { return Output; }

	int32 GetWidth() const { return Width; }
	int32 GetHeight() const { return Height; }

private:
	// 定数バッファ 3 つ（レンズ・設定が変わると作り直す）
	struct FConstantBuffers
	{
		FBufferResourceHandle Prepass;
		FBufferResourceHandle Main;
		FBufferResourceHandle Filter;
	};

	// 手放したあとも、記録済みの命令が使うかもしれない定数バッファ（数フレームたってから解放する）
	struct FRetiredBuffers
	{
		FConstantBuffers Buffers;
		int32 Age = 0;
	};

	// 定数バッファを作り直す（作れなければ false で、今のものを保つ）
	bool UpdateConstants( const FAmbientOcclusionConstants& Wanted );
	void ReleaseBuffers( const FConstantBuffers& Buffers ) const;
	// Create の途中の失敗で、手放す
	bool Fail( const char* Reason );

	bool bValid = false;
	bool bLoggedRecordFailure = false;
	int32 Width = 0;
	int32 Height = 0;
	int32 MipCount = 0;
	FAmbientOcclusionSettings Settings;

	// 入力の変換: 奥行き（32 ビット 1 チャンネル）と法線（16 ビット RGBA）の描画先と、その 2 つのピクセルシェーダー
	TSharedPtr<CShader> DepthPixel;
	TSharedPtr<CShader> NormalPixel;
	TSharedPtr<CRenderTarget> DepthTarget;
	TSharedPtr<CRenderTarget> NormalTarget;
	// できた画像（可視率）
	TSharedPtr<CComputeTexture> Output;

	// 計算のプログラム
	FComputePipelineHandle PrepassProgram;
	FComputePipelineHandle MainProgram;
	FComputePipelineHandle FilterProgram;
	FComputePipelineHandle ExpandProgram;

	// 計算の画像: 段ごとに詰めたデータ（R32_UINT）、主処理・ぼかしの出力（R8）、遮蔽の表（三次元）
	FTextureResourceHandle Packed;
	FTextureResourceHandle Raw;
	FTextureResourceHandle Filtered;
	FTextureResourceHandle Table;

	// 定数バッファ: 今のもの・広げる計算の分（大きさだけで決まる）・手放したもの
	FConstantBuffers Current;
	FAmbientOcclusionConstants CurrentConstants;
	bool bHasConstants = false;
	FBufferResourceHandle ExpandConstants;
	TArray<FRetiredBuffers> Retired;
};
