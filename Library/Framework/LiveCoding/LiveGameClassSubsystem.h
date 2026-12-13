// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/Map.h"
#include "Library/Core/Interfaces/Platform/ILiveGameSession.h"
#include "Library/Core/Interfaces/Tickable/ITickable.h"
#include "Library/Framework/LiveCoding/LiveModuleBuild.h"
#include "Library/Framework/Subsystem/GameInstanceSubsystem.h"

class CComponent;
class CGameObject;
class CScene;
struct FLiveGameClass;

// ゲームインスタンスが全シーンの登録クラスを一括して差し替える。物体に DLL の参照を残さない。
class CLiveGameClassSubsystem final : public CGameInstanceSubsystem, public ITickable
{
public:
	// 開発用のソースとビルド情報があるゲームで有効にする。自己検査と配布物では起動しない。
	bool ShouldCreateSubsystem( CGameInstance& GameInstance ) const override;
	// 明示的に起動時の反映を指定したときだけ最初のビルドを要求する。
	void Initialize( FSubsystemCollection& Collection ) override;
	// シーンの更新前に、完了した候補の検査と手動操作を処理する。
	void Tick( float32 DeltaTime ) override;
	// ゲーム終了時に先に検索を止め、その後で DLL を解放する。
	void Deinitialize() override;
	// 次の世代を要求する。ビルド中またはゲームスレッド以外からの要求なら偽。
	bool Compile();
	// 描画と更新の呼び出し時だけ参照できる。未登録の型と他のゲームの物体なら空。
	static const FLiveGameClass* Find( const CGameObject& Owner, const CComponent* Component = nullptr );
	// このゲームに属し、実際の型が登録と一致するシーンの関数表を返す。対象外なら空。
	static const FLiveGameClass* Find( const CScene& Scene );
	// 開発中の画面に表示するビルド結果。
	FString GetStatus() const;
	// 起動後にビルドを要求するまでは、ゲームの表示を変えない。
	bool HasRequestedBuild() const { return bRequested; }

private:
	// 全登録クラスの一対一の対応とサイズが確認できた場合だけ関数表を切り替える。
	bool TryAdopt( TUniquePtr<ILiveModule> Candidate );

	static thread_local CLiveGameClassSubsystem* Current; // ゲームスレッド以外では常に空。
	CLiveModuleBuild Build; // 通常のソースと専用モジュールのビルドは互いに独立。
	TUniquePtr<ILiveGameSession> Session; // エディターが無い場合もゲーム単体の操作は有効。
	TUniquePtr<ILiveModule> Active; // 実行中のコードの所有者。
	TMap<const std::type_info*, const FLiveGameClass*> Classes; // 本体の型から DLL の関数表を引く。
	int32 Generation = 0; // 反映成功時だけ進む番号。
	bool bRequested = false; // 初回コンパイルを要求済みか。
	bool bIDEChordDown = false; // 開発ツールでの長押しによる再ビルドを防ぐ。
};
