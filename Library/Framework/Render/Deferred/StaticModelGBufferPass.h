// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Interfaces/Render/IShader.h"
#include "Library/Core/Memory/SharedPtr.h"

class CShader;
class FDrawContext;
class FStaticModelPassMesh;
class FString;
struct FCamera;
struct FCameraViewport;
struct FMatrix4x4;

// 準備済みの固定モデルを、現在のビューに合う形状と材質で G-buffer へ書く。
class CStaticModelGBufferPass
{
public:
	// ゲームスレッドで固定モデルの頂点変換を準備する。画素シェーダーを明示する Forward パスで使う。
	bool InitializeVertex( FString* OutMessage = nullptr );
	// ゲームスレッドで全シェーダーを一度だけ作る。失敗時は指定先に理由を返し、次の呼び出しで再試行できる。
	bool Initialize( FString* OutMessage = nullptr );
	// 透視カメラに対応する段の全範囲を記録する。不出力時はfalseで記録先を変更しない。
	// G-buffer・深度・カリング・合成・貼り方は呼び出し側が設定する。画素シェーダーを渡すと、個体の不透明度（0〜1）を COLOR0.a に受けて別のパスへ描ける。
	// 切り抜き範囲を別パスへ描く場合は、b12 のしきい値と画像有無を読む MaskedPixel も渡す。
	// 標準のG-buffer用シェーダーには不透明な個体だけを記録する。
	// 記録した命令の実行完了まで、パス・メッシュ・差し替えシェーダーを保持する。
	bool Record( FDrawContext& Draw, const FStaticModelPassMesh& Mesh, const FMatrix4x4& World, const FCamera& Camera, const FCameraViewport& Viewport, FShaderHandle SolidPixel = {}, FShaderHandle TexturedPixel = {}, int32 TextureStage = 0, float32 Opacity = 1.0f, FShaderHandle MaskedPixel = {} ) const;

	// 選択済みの段と材質範囲を一つだけ記録する。標準 G-buffer は半透明材質を拒み、透過用の画素シェーダーは呼び出し側が渡す。
	// 引数やシェーダー・容量に不備があれば、記録先を変更せず false を返す。
	bool RecordSection( FDrawContext& Draw, const FStaticModelPassMesh& Mesh, const FMatrix4x4& World, const FCamera& Camera, const FCameraViewport& Viewport, int32 Level, int32 SectionIndex, FShaderHandle SolidPixel = {}, FShaderHandle TexturedPixel = {}, int32 TextureStage = 0, float32 Opacity = 1.0f, FShaderHandle MaskedPixel = {} ) const;

private:
	// 全範囲と単独範囲で共通の頂点変換と、追記前の容量検査を行う。
	bool RecordGeometry( FDrawContext& Draw, const FStaticModelPassMesh& Mesh, const FMatrix4x4& World, const FCamera& Camera, const FCameraViewport& Viewport, int32 Level, int32 SectionIndex, FShaderHandle SolidPixel, FShaderHandle TexturedPixel, int32 TextureStage, float32 Opacity, FShaderHandle MaskedPixel ) const;

	TSharedPtr<CShader> Vertex; // 詳細度と材質によらず共通のモデル頂点変換。
	TSharedPtr<CShader> Solid; // 頂点色だけを書く画素シェーダー。
	TSharedPtr<CShader> Textured; // 画像と頂点色を掛け合わせる画素シェーダー。
	TSharedPtr<CShader> Masked; // 材質の被覆率がしきい値に届いた画素だけを書く。
};
