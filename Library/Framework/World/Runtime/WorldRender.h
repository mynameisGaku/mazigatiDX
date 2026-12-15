#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Types/Callable.h"
#include "Library/Framework/Render/Camera/Billboard.h"
#include "Library/Framework/Render/Mesh/MeshRender.h"
#include "Library/Framework/World/Definition/WorldDefinition.h"
#include "Library/Framework/Render/State/Lighting.h"

class FDrawContext;
struct FCamera;
class CMaterial;
struct FMaterialSceneState;
class FStaticModelSurface;
struct FModelAnimator;
class IImage;

//=============================================================================
// ワールドの部品を、描く形（Framework の描画データ）にする
//   実行時の設置（WorldBuiltinSpawners.cpp）も、エディタのビューポートも、同じ関数で作る。
//   エディタで見えるものと、ゲームで見えるものが食い違わないようにするため。
//=============================================================================
namespace NWorld
{
	// 太陽の方位と高度からワールドに固定した平行光を作る。角度は度、照度はルクス。
	FLight MakeSunLight( const FWorldEnvironment& Environment );

	// 空と地面からの照り返しを、鏡面反射を持たない補助光で近似する。
	FLight MakeSkyLight( const FWorldEnvironment& Environment );

	// カメラの傾きに合わせて空と地面を描く。無効なカメラや空の描画先は無視する。
	void DrawSky( FDrawContext& Draw, const FWorldEnvironment& Environment, int32 Width, int32 Height, const FCamera& Camera );

	// 縦の視野角とカメラの前方の高さから空を描く。幅か高さが正でなければ描かない。
	void DrawSky( FDrawContext& Draw, const FWorldEnvironment& Environment, int32 Width, int32 Height, float32 ForwardY, float32 FovY );

	// 視点ごとの HDR 設定と描画先をまとめて記録する。失敗したら PopTarget は不要。
	bool PushViewTarget( FDrawContext& Draw, const TSharedPtr<IImage>& Target, const FWorldEnvironment& Environment, uint32 ViewId = 0 );

	// ワールド全域の画面効果を別の描画先へ記録する。無効・準備失敗時は false を返し、呼び出し側は元の画像を使う。
	bool DrawWorldPostProcess( FDrawContext& Draw, const FWorldEnvironment& Environment, const TSharedPtr<IImage>& Scene, TSharedPtr<CMaterial>& InOutMaterial, int32 Width, int32 Height );

	EDrawQuadOrient ToQuadOrient( EWorldBillboardMode Mode );

	// 定義のビルボードから、描く FBillboard を作る。Texture は読み込み済みのもの。
	// 画像の一部（bUseRect）を使えなかったとき（画像の大きさがまだ分からない・矩形が空）は、全体を使って OutRectApplied を false にする
	FBillboard MakeBillboard( const FWorldBillboard& Spec, const TSharedPtr<CTexture>& Texture, bool* OutRectApplied = nullptr );

	// 配置の反転に合わせて外側を描き、次の描画のために面の設定を戻す。無効なメッシュは記録しない。
	void RecordPlacedMesh( FDrawContext& Draw, const FMeshRenderer& Mesh, const FTransform& World, CMeshSurfacePass* Scene = nullptr );

	// この画面のカメラ、太陽、空を表面シェーダーに渡す。時間は秒。
	FMaterialSceneState MakeSurfaceScene( const FWorldEnvironment& Environment, const FCamera& Camera, int32 Width, int32 Height, float32 Time );

	// 背景の色や深度を読む表面は半透明の場合に限って受け付ける。
	bool CanApplyMeshSurface( const CMaterial& Material );

	// 指定したスロットの頂点と材質を用意する。読込・形状検査に失敗したら空を返す。
	TSharedPtr<const FMeshSurface> MakeMeshSurface( TArrayView<const FMeshVertex> Vertices, TArrayView<const uint32> Indices, const FString& Path );

	// 元のモデルを変更せず、この配置の静的形状にだけ材質を上書きする。準備できなければ false。
	bool PrepareStaticModelMaterials( FModelAnimator& Animator, const FWorldModel& Model, const TSharedPtr<const FStaticModelSurface>& Surface );

	// 編集メッシュから、描く FMeshRenderer を作る（描く頂点・インデックスを作って、バッファにし、材質ごとの範囲・色・画像を付ける）。
	// LoadTexture は、材質の画像のファイル（空でないときだけ）から、画像を読み込む関数（読み込めなければ、空のポインタを返す）。nullptr でもよい（色だけで描く）。
	// 使える面が無い・バッファが作れない（バックエンドが動いていない）ときは、結果の Buffer が空（IsValid() が false）
	FMeshRenderer MakeMeshRenderer( const FEditMesh& Mesh, const TCallable<TSharedPtr<CTexture>( const FString& )>& LoadTexture );
}
