// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/ArrayView.h"
#include "Library/Core/Interfaces/Render/IShader.h"
#include "Library/Core/Memory/SharedPtr.h"

class FDrawContext;
class ITextureDrawSource;
class FShaderMeshSnapshot;
struct FCamera;
struct FMatrix4x4;
struct FVector3;
struct FStaticModelDrawView;
struct FStaticModelPassMeshData;

// 固定モデルの全詳細度を、材質順のシェーダー描画として共有する不変値。
class FStaticModelPassMesh
{
public:
	// 所有付きの基準形状と下位段を一度だけ変換する。個体は不透明であること。切り抜き・半透明を明示した範囲では、画像と頂点のアルファも取り込む。
	// 画像を持つ材質には同じ実行先の照会先が必要。透過を指定しない範囲は準備後も全画素が不透明であること。切り出した画像や不正な範囲では無効値を返す。
	// 個体の不透明度・段構成・画像の内容が変わったときは、新しいビューで作り直す。
	static FStaticModelPassMesh Create( const FStaticModelDrawView& Base, ITextureDrawSource* Textures = nullptr );
	// 全段の形状・材質・境界が同じで、現在の画像が各範囲の被覆条件を満たすなら、準備済みの値を再利用できる。
	bool CanReuse( const FStaticModelDrawView& Base, ITextureDrawSource* Textures ) const;
	// 全段が正しく準備されたかを返す。
	bool IsValid() const { return Data.IsValid(); }
	// 基準形状を含む段の数を返す。未作成は0。
	int32 GetNumLevels() const;
	// 現在の表示カメラと配置からForwardと同じ段を選ぶ。未作成・判定不能は0。
	int32 SelectLevel( const FMatrix4x4& World, const FCamera& Camera ) const;
	// 指定段の材質範囲数を返す。無効な段は0。
	int32 GetNumSections( int32 Level ) const;
	// 元モデルの材質番号を返す。段または範囲が無効なら INDEX_NONE。
	int32 GetSectionMaterial( int32 Level, int32 Section ) const;
	// 準備済みの形状を借りる。段または範囲が無効なら空。値の所有者は記録中に生存させる。
	TArrayView<const FShaderMeshSnapshot> GetSectionMeshes( int32 Level, int32 Section ) const;
	// 指定段が半透明材質を含むかを返す。無効な段は false。
	bool HasTranslucentSection( int32 Level ) const;
	// 指定範囲が材質で半透明を宣言しているかを返す。無効な段・範囲は false。
	bool IsSectionTranslucent( int32 Level, int32 Section ) const;
	// この段・範囲が参照する全頂点を囲む箱の中心をモデル座標で返す。範囲外は原点。
	FVector3 GetSectionCenter( int32 Level, int32 Section ) const;
	// 頂点シェーダーを設定した状態で、指定段の全範囲を材質順に描く。半透明材質を含む段は別途並べ替えが必要なため拒む。
	// 画像と画素シェーダーは同じ実行先のものを使い、この値とシェーダーを命令の実行完了まで保持する。
	// 切り抜き範囲があれば MaskedPixel が必要。画素 b12 の x は閾値、y は拡散画像を持つ場合 1。未指定なら記録しない。
	bool Record( FDrawContext& Draw, FShaderHandle SolidPixel, FShaderHandle TexturedPixel, int32 TextureStage = 0, int32 Level = 0, FShaderHandle MaskedPixel = {} ) const;

private:
	friend class CStaticModelGBufferPass;
	// 指定段を全て記録するための容量・画素シェーダー・画像段を事前に確かめる。
	bool CanRecord( int64 UsedWords, FShaderHandle SolidPixel, FShaderHandle TexturedPixel, int32 TextureStage, int32 Level, FShaderHandle MaskedPixel, int32 SectionIndex ) const;
	// 検査済みの範囲を描く。INDEX_NONE は指定段の全範囲。
	void RecordChecked( FDrawContext& Draw, FShaderHandle SolidPixel, FShaderHandle TexturedPixel, int32 TextureStage, int32 Level, FShaderHandle MaskedPixel, int32 SectionIndex ) const;
	TSharedPtr<const FStaticModelPassMeshData> Data; // 各段の命令と、画像の寿命を保持する元モデル。
};
