// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/ArrayView.h"
#include "Library/Core/Render/TextureResourceHandle.h"
#include "Library/Core/Render/ComputeTextureCapabilities.h"
#include "Library/Core/Render/RenderTargetCapabilities.h"
#include "Library/Core/Render/TextureDrawView.h"
#include "Library/Math/Color.h"

// 画像のGPU資源を作り、所有する窓口。ファイル・codec・ImGuiを知らない。
// ゲームスレッドから呼ぶ。アセットの登録と、この資源の登録を混同しない。
class IRenderTextureResources
{
public:
	// 窓口経由の破棄を許可する。所有者がGPUの完了まで生存させる。
	virtual ~IRenderTextureResources() = default;
	// 左上から行順の非乗算済みRGBA8を呼び出し中に複写する。
	// 不正な寸法・画素・作成失敗は無効値。既存資源へ影響しない。
	virtual FTextureResourceHandle CreateTextureRGBA8( int32 Width, int32 Height, const FColor32* Pixels ) = 0;
	// 同じ内容を、縮小して描いても綺麗に見えるよう、ミップマップ（半分ずつに縮めた画像の列）つきで作る（画像のファイルなど、作ったあと内容をほとんど変えない画像向け）。
	// ミップマップを作らない実装・見た目の水準（ERenderLook::Compat）では、CreateTextureRGBA8 と同じ。UpdateTextureRGBA8 は、ミップマップも作り直す。
	virtual FTextureResourceHandle CreateTextureRGBA8Mipped( int32 Width, int32 Height, const FColor32* Pixels ) { return CreateTextureRGBA8( Width, Height, Pixels ); }
	// 実行先のcompute画像の能力を返す。未対応・照会失敗ではOutを保ってfalse。
	virtual bool GetComputeTextureCapabilities( FComputeTextureCapabilities &Out ) const { return false; }
	// 初期RGBA8を所有する読み書き可能なcompute画像を作る。描画でも使える。未対応・不正入力では無効値。
	virtual FTextureResourceHandle CreateComputeTextureRGBA8( int32 Width, int32 Height, const FColor32 *Pixels ) { return {}; }
	// 初期FColor（HDR可・有限値必須）を所有する読み書き可能なRGBA16F compute画像を作る。描画でも使える。
	virtual FTextureResourceHandle CreateComputeTextureRGBA16F( int32 Width, int32 Height, const FColor *Pixels ) { return {}; }
	// 実行先の描画先画像と読み取れる深度の能力を返す。未対応・照会失敗ではOutを保ってfalse。
	virtual bool GetRenderTargetCapabilities( FRenderTargetCapabilities &Out ) const { return false; }
	// 初期色で塗ったRGBA8の描画先画像を作る。通常描画やcomputeのRead入力でも使える。未対応・不正入力では無効値。
	virtual FTextureResourceHandle CreateRenderTargetRGBA8( int32 Width, int32 Height, FColor32 ClearColor = FColor32( 0, 0, 0, 255 ) ) { return {}; }
	// 初期色（有限値必須）で塗ったRGBA16FのHDR描画先画像を作る。カスタム描画・computeのRead入力でも使える。
	virtual FTextureResourceHandle CreateRenderTargetRGBA16F( int32 Width, int32 Height, FColor ClearColor = FColor( 0.0f, 0.0f, 0.0f, 1.0f ) ) { return {}; }
	// 初期値（有限値必須）で塗ったR32Float単一成分カラー描画先を作る。カスタム描画・compute/graphicsのR32Float Read入力でも使える。
	virtual FTextureResourceHandle CreateRenderTargetR32Float( int32 Width, int32 Height, float32 ClearValue = 1.0f ) { return {}; }
	// 初期深度（0.0〜1.0）で塗った読み取れるD32深度を作る。描画パスの深度とcomputeのR32Float Read入力で使える。
	virtual FTextureResourceHandle CreateDepthTextureD32( int32 Width, int32 Height, float32 ClearDepth = 1.0f ) { return {}; }
	// 同一寸法・同グループ形式（RGBA8相互、RGBA16F相互、またはR32Floatカラー相互）のGPU画像全領域をコピーする。
	virtual bool CopyTexture( FTextureResourceHandle Source, FTextureResourceHandle Destination ) { return false; }
	// RGBA8画像の全画素をCPU配列へ読み戻す。失敗時は出力を一切変更しない。
	virtual bool ReadTextureRGBA8( FTextureResourceHandle Texture, TArray<FColor32> &OutPixels, int32 &OutWidth, int32 &OutHeight ) { return false; }
	// RGBA16F画像の全画素をFColor配列へ読み戻す。失敗時は出力を一切変更しない。
	virtual bool ReadTextureRGBA16F( FTextureResourceHandle Texture, TArray<FColor> &OutPixels, int32 &OutWidth, int32 &OutHeight ) { return false; }
	// R32Floatカラー画像の全画素をfloat32配列へ読み戻す。深度画像や別形式では出力を変更せずfalse。
	virtual bool ReadTextureR32Float( FTextureResourceHandle Texture, TArray<float32> &OutValues, int32 &OutWidth, int32 &OutHeight ) { return false; }
	// 同じ寸法で内容を更新する。失敗時は内容と借用viewを保つ。
	// 更新前に取得したviewは、それを使ったGPU処理が完了するまで保つ。
	virtual bool UpdateTextureRGBA8( FTextureResourceHandle Texture, int32 Width, int32 Height, const FColor32* Pixels ) = 0;
	// 番号を直ちに無効にする。借用viewの資源はGPU完了後に解放する。
	// 無効・解放済みの番号は無視し、別の資源へ作用しない。
	virtual void ReleaseTexture( FTextureResourceHandle Texture ) = 0;
	// 描画中だけ使うviewを貸す。失敗時はOutを保つ。
	// 更新・解放前のviewも記録済みの描画で使える。APIを跨いで共有しない。
	virtual bool GetTextureResourceView( FTextureResourceHandle Texture, FTextureDrawView& Out ) const = 0;
	// 線形データ画像の各成分を独立して平均したミップを作る。未対応の実装は段なしで作る。
	virtual FTextureResourceHandle CreateTextureRGBA8DataMipped( int32 Width, int32 Height, const FColor32* Pixels ) { return CreateTextureRGBA8( Width, Height, Pixels ); }
	// R32UIntの計算用画像を指定のミップ段数で確保する。各段は読み出す前に書き込む。寸法・段数が不正、または未対応なら無効値。
	virtual FTextureResourceHandle CreateComputeTextureR32UInt( int32 Width, int32 Height, uint32 MipLevels ) { return {}; }
	// R8UNormの単一成分画像を確保する。computeが書き込み、読み取りにも使う。各画素は読む前に書き込む。寸法が不正、または未対応なら無効値。
	virtual FTextureResourceHandle CreateComputeTextureR8UNorm( int32 Width, int32 Height ) { return {}; }
	// 三次元のR16UIntの読み取り専用画像を作る。値はX・Y・Zの順（Xが最も速い）に Width*Height*Depth 個。寸法・個数が不正、または未対応なら無効値。
	virtual FTextureResourceHandle CreateComputeTexture3DR16UInt( int32 Width, int32 Height, int32 Depth, TArrayView<const uint16> Values ) { return {}; }
};
