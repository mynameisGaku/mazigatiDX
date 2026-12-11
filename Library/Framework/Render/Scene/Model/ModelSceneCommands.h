// SPDX-License-Identifier: MIT
#pragma once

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

// 通常の描画命令から、一つの透視カメラと照明で描く固定モデルの形状・配置・個体不透明度を収集する。
class CModelSceneCommands
{
public:
	// ゲームスレッドで一つ以上の Model を読み取る。BeginScene3D/EndScene3D は任意の一組で、指定時はその中だけにモデルを置く。
	// 個体の不透明度は0〜1。頂点・画像は全域不透明か、材質に切り抜きのしきい値が必要。3Dキーは個体と同じ分類のOpaqueまたはTranslucentを指定する。
	// Push/PopLight・DefaultLight・AmbientLight・同一カメラの Push/Pop に対応する。照明無効・他の状態・変形は理由付きで失敗する。
	// 成功した全体だけを交換する。コピーは旧版の画像・形状を保持する。記録済みの命令を実行するまでその版を、破棄まで登録元を生存させる。
	bool Capture( const FDrawSpan& Commands, const FCamera& Camera, const FCameraViewport& Viewport, IStaticModelSource& Models, ITextureDrawSource* Textures, FString* OutMessage = nullptr );
	// ビュー共通のカメラ・照明命令を各範囲の初期状態にし、オブジェクト・ECS の描画を入力順で収集する。
	// 各範囲のカメラ・ライト・3D キーは次に渡さない。空の範囲は飛ばし、モデルがない場合や一部が未対応の場合は旧版を保つ。
	bool CaptureSpans( TArrayView<const FDrawSpan> Spans, const FDrawSpan& ViewState, const FCamera& Camera, const FCameraViewport& Viewport, IStaticModelSource& Models, ITextureDrawSource* Textures, FString* OutMessage = nullptr );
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
	// 指定個体の不透明度を返す。1は不透明、0は描画を省く。番号は0以上、個体数未満。
	float32 GetOpacity( int32 Index ) const;
	// 半透明の個体番号を遠い順に借りる。同じ奥行きは入力順。明示キーがない個体は境界の中心、境界がないときは配置原点の奥行きを使う。
	const TArray<int32>& GetTranslucentOrder() const;

private:
	TSharedPtr<const FModelSceneCommandsData> Data; // 取り込み成功時だけ入れ替える不変のシーン。
};
