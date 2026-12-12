// SPDX-License-Identifier: MIT
#pragma once

#include "ModelSceneDrawRange.h"
#include "ModelSceneMaterialBinding.h"
#include "Library/Core/Collection/ArrayView.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Render/DrawSpan.h"
#include "Library/Core/Types/TypeDefinition.h"

class FString;
class FStaticModelPassMesh;
class IStaticModelSource;
class ITextureDrawSource;
struct FCamera;
struct FCameraViewport;
struct FColor;
struct FLight;
struct FMatrix4x4;
struct FModelSceneCommandsData;
struct FModelSceneSurfaceDraw;

// 通常の描画命令から、一つの透視カメラと照明で描く固定モデルの形状・配置・個体不透明度を収集する。
class CModelSceneCommands
{
public:
	// ゲームスレッドで一つ以上の Model を読み取る。BeginScene3D/EndScene3D は任意の一組で、指定時はその中だけにモデルを置く。
	// 透過する頂点・画像には材質の切り抜きまたは半透明指定が必要。半透明材質のある段またはフェード中の個体はTranslucentキーを受け付ける。
	// Push/PopLight・DefaultLight・AmbientLight・同一カメラの Push/Pop に対応する。照明無効・他の状態・変形は理由付きで失敗する。
	// 成功した全体だけを交換する。コピーは旧版の画像・形状を保持する。記録済みの命令を実行するまでその版を、破棄まで登録元を生存させる。
	bool Capture( const FDrawSpan& Commands, const FCamera& Camera, const FCameraViewport& Viewport, IStaticModelSource& Models, ITextureDrawSource* Textures, FString* OutMessage = nullptr );
	// ビュー共通のカメラ・照明命令を各範囲の初期状態にし、オブジェクト・ECS の描画を入力順で収集する。
	// 各範囲のカメラ・ライト・3D キーは次に渡さない。空の範囲は飛ばし、モデルがない場合や一部が未対応の場合は旧版を保つ。
	// MaterialBindings は個体と選択段の指定材質だけを置き換える。重複や無効な Surface 材質は拒む。
	bool CaptureSpans( TArrayView<const FDrawSpan> Spans, const FDrawSpan& ViewState, const FCamera& Camera, const FCameraViewport& Viewport, IStaticModelSource& Models, ITextureDrawSource* Textures, FString* OutMessage = nullptr, TArrayView<const FModelSceneMaterialBinding> MaterialBindings = {} );
	// 一度以上取り込みに成功したかを返す。
	bool IsValid() const { return Data.IsValid(); }
	// 記録時のカメラを借りる。取り込み成功後に呼ぶ。
	const FCamera& GetCamera() const;
	// 記録時の描画先の大きさを借りる。取り込み成功後に呼ぶ。
	const FCameraViewport& GetViewport() const;
	// 全モデルに共通の光を借りる。既定光が有効なら先頭。取り込み成功後に呼ぶ。
	const TArray<FLight>& GetLights() const;
	// モデルに共通の環境光を借りる。取り込み成功後に呼ぶ。
	const FColor& GetAmbient() const;
	// 元の描画順の個体数を返す。未作成なら0。
	int32 GetNumModels() const;
	// 指定個体の準備済み形状を借りる。番号は0以上、個体数未満。
	const FStaticModelPassMesh& GetMesh( int32 Index ) const;
	// 指定個体のワールド行列を借りる。番号は0以上、個体数未満。
	const FMatrix4x4& GetWorld( int32 Index ) const;
	// 取り込み時のカメラで選んだ詳細度を返す。番号は0以上、個体数未満。
	int32 GetLevel( int32 Index ) const;
	// 指定個体の不透明度を返す。0は描画を省く。番号は0以上、個体数未満。
	float32 GetOpacity( int32 Index ) const;
	// 色と深度を書く範囲を入力順で借りる。未作成は空。
	const TArray<FModelSceneDrawRange>& GetOpaqueRanges() const;
	// 半透明範囲を遠い順で借りる。深度が等しければ配置順、同じ配置では材質範囲順を保つ。未作成は空。
	const TArray<FModelSceneDrawRange>& GetTranslucentRanges() const;
	// 通常材質の代わりに記録する、選択段の Surface 描画を借りる。未作成は空。
	TArrayView<const FModelSceneSurfaceDraw> GetBoundSurfaces() const;
	// 半透明の描画に参加する個体を、最初に範囲が登場する順で一度ずつ返す。未作成は空。
	const TArray<int32>& GetTranslucentOrder() const;

private:
	TSharedPtr<const FModelSceneCommandsData> Data; // 取り込み成功時だけ入れ替える不変のシーン。
};
