// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/String.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Framework/Asset/Gpu/Shader.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Types/ShaderVertex.h"
#include "Library/Math/Matrix4x4.h"

class CAssetSubsystem;
struct FMaterialSceneState;

//=============================================================================
// CMaterialSceneDepth: 後ろにある不透明な物の深度（水の深さを測るための、カメラから見た深度の画像）
//   水・ガラス・霧のように、面の向こうの不透明な物までの距離で色や透明度が変わるマテリアル（OpaqueThickness ノード）が読む。
//   不透明な形を、このクラスへ、もう一度描いておく（影のマップ CMaterialShadowMap と同じ使い方。光でなく、カメラから見る）。
//   画像には、カメラが向く向きの距離を Far で割った値（0〜1。何も描かれていない所は 1）が入る（ワールドの位置から求める。SV_Position.w は、バックエンドで意味が違う）。
//
//   TSharedPtr<CMaterialSceneDepth> Depth = CMaterialSceneDepth::Create( *Assets, "SceneDepth", 1280, 640 );   // 描く先と同じ大きさ（小さくしてもよい）
//
//   // 毎フレーム: ① 不透明な形の深度を描く（場面を描く前に。Scene は、場面を描くものと同じカメラ・同じ描く先の大きさ）
//   Scene.SetCamera( Camera, Viewport );
//   if ( Depth->Begin( Draw, Scene ) )
//   {
//       Depth->DrawMesh( Draw, Vertices, NumVertices, Indices, NumIndices, World );
//       Depth->End( Draw );
//   }
//   // ② 場面を描く: 不透明な物を描いたあとで、水を描く
//   Scene.OpaqueDepth = Depth;
//   Water->BeginSurface( Draw, Scene );
//
//   - 水自身は、描かない（水の後ろにある、不透明な物だけ）。半透明な物も、描かない。
//   - Begin は、描画先を替え、奥行きの比較と書き込みを有効に、ブレンドを Opaque にする（End で、描画先は戻る。奥行きとブレンドは、戻さない）。
//   - 作るのは、メインスレッドだけ（画像とシェーダーを作る）。Begin・DrawMesh・End は、記録するだけなので、どのスレッドでもよい。
//=============================================================================
class CMaterialSceneDepth
{
public:
	// 作る（Width x Height の、深度を書く画像と、深度を書くシェーダー）。作れなければ null
	static TSharedPtr<CMaterialSceneDepth> Create( CAssetSubsystem& Assets, const FString& Name, int32 Width, int32 Height );

	int32 GetWidth() const { return Width; }
	int32 GetHeight() const { return Height; }
	const TSharedPtr<CRenderTarget>& GetTarget() const { return Target; }

	// カメラから見た深度を、画像へ描き始める（全体を「遠い」で消す）。画像・シェーダーが無い、場面の値が使えないときは、何も記録せず false（DrawMesh・End を呼ばない）
	bool Begin( FDrawContext& Draw, const FMaterialSceneState& Scene );
	// 不透明な形を描く（マテリアルの DrawSurfaceMesh と同じ頂点）
	bool DrawMesh( FDrawContext& Draw, const FShaderVertex3D* Vertices, int32 NumVertices, const uint16* Indices, int32 NumIndices, const FMatrix4x4& World );
	void End( FDrawContext& Draw );

private:
	CMaterialSceneDepth() = default;

	TSharedPtr<CRenderTarget> Target;
	TSharedPtr<CShader> Vertex;
	TSharedPtr<CShader> Pixel;
	int32 Width = 0;
	int32 Height = 0;
};
