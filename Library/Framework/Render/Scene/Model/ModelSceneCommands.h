// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Types/TypeDefinition.h"

template<typename T> class TArray;
class FString;
class FStaticModelPassMesh;
class IStaticModelSource;
class ITextureDrawSource;
struct FCamera;
struct FCameraViewport;
struct FColor;
struct FDrawSpan;
struct FLight;
struct FMatrix4x4;
struct FModelSceneCommandsData;

// 通常の描画命令から、一つの透視カメラと照明で描く不透明な固定モデルを収集する。
class CModelSceneCommands
{
public:
	// ゲームスレッドで一つ以上の Model を読み取る。BeginScene3D/EndScene3D は任意の一組で、指定時はその中だけにモデルを置く。
	// Push/PopLight・DefaultLight・AmbientLight・同一カメラの Push/Pop・不透明キーを受け付ける。照明無効・他の状態・変形は理由付きで失敗する。
	// 成功した全体だけを交換する。コピーは旧版の画像・形状を保持する。記録済みの命令を実行するまでその版を、破棄まで登録元を生存させる。
	bool Capture( const FDrawSpan& Commands, const FCamera& Camera, const FCameraViewport& Viewport, IStaticModelSource& Models, ITextureDrawSource* Textures, FString* OutMessage = nullptr );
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

private:
	TSharedPtr<const FModelSceneCommandsData> Data; // 取り込み成功時だけ入れ替える不変のシーン。
};
