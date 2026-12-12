// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Render/Scene/Model/SceneRenderPath.h"
#include "ModelSceneGpuTimingQueries.h"
#include "ModelSceneGpuTimingResult.h"

class CModelSceneCommands;
class IGpuTimestampResources;

// ゲームスレッドで一つのビューの GPU 時計を所有する。登録元は Reset または破棄まで生存させる。
class CModelSceneGpuTimings
{
public:
	// 初回は計測無効。ビューごとに独立した所有者を作る。
	CModelSceneGpuTimings() = default;
	// 未回収の問い合わせを登録元に返す。
	~CModelSceneGpuTimings();
	CModelSceneGpuTimings( const CModelSceneGpuTimings& ) = delete;
	CModelSceneGpuTimings& operator=( const CModelSceneGpuTimings& ) = delete;

	// 前の結果を破棄し、新しいビューの登録元を調べる。未対応や未指定の場合も通常描画は使える。
	bool Initialize( IGpuTimestampResources* InResources );
	// すべての問い合わせを解放し計測を止める。ビュー・登録元を外す前に呼ぶ。
	void Reset();
	// このビューの登録元で GPU タイムスタンプを使用できるか。
	bool IsSupported() const { return Resources != nullptr; }
	// 初期化後、枯渇・GPU 異常・未提出などで取得できなかった記録数。
	uint64 GetDroppedSamples() const { return DroppedSamples; }
	// 最後に揃った一回分の時間とライト数。Poll の直後にゲームスレッドで読む。
	const FModelSceneGpuTimingResult& GetLatest() const { return Latest; }
	// 前の完了分を回収し、一回の描画で実行する区間だけを確保する。未対応・枠不足では無効値。
	// 標準のモデル描画は内部で呼ぶ。個別に記録する場合は各区間を同じ描画先の中で一度ずつ開閉する。
	FModelSceneGpuTimingQueries Prepare( ESceneRenderPath Path, const CModelSceneCommands& Scene, bool bExtraTranslucent = false );
	// 指定した番号の未提出の命令を破棄したときに、その計測を取り消す。
	void Cancel( uint64 SampleId );
	// GPU を待たずに、全区間が完了した最も新しい記録を公開する。
	void Poll();

private:
	struct FPendingSample
	{
		FModelSceneGpuTimingQueries Queries; // この記録のために新規取得した番号。過去の結果を再利用しない。
		FModelSceneGpuTimingResult Result; // ライト数と、GPU がすでに返した区間の値。
	};
	// 四区間の番号を登録元へ返し、保留枠を空ける。
	void Release( FPendingSample& Sample );

	IGpuTimestampResources* Resources = nullptr; // ビューの所有者が保持する登録元。
	FPendingSample Pending[4]; // GPU の完了を待たず、最大四回分まで並行して記録する。
	FModelSceneGpuTimingResult Latest; // 全区間が揃い、最後に公開した結果。
	uint64 Sequence = 0; // 再初期化も含めて番号を進め、古い取消が新しい記録に当たるのを防ぐ。
	uint64 DroppedSamples = 0; // 取りこぼした回数。Initialize または Reset で戻す。
};
