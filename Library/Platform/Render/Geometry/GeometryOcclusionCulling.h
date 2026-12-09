// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Platform/Render/Geometry/GeometryExecution.h"
#include "Library/Platform/Render/Geometry/GeometryOcclusionBuffer.h"
#include "Library/Platform/Render/Geometry/GeometryViewCulling.h"

// 同じフレームの遮蔽カリング（先に描いた、深度を書く面に、完全に隠れる図形を、描かずに省く）の、3D の命令の実行側への窓口。
// 覚えた面は、実行側の外（描画の実行のサブシステム）が持つ CGeometryOcclusionBuffer（Run.Occlusion）にあり、Span をまたいで使う。
// 覚えた面が、まだ GPU の深度と合っているかは、描画先の深度のバージョン（IRenderGeometry3D::GetDepthVersion）で守る:
//   追跡する操作（BeginTracked から EndTracked まで。命令 1 つ・まとめた図形を出すこと）の外で、バージョンが進んだら（消去・描画先の切り替え・ほかの描画など）、覚えた面を忘れる。
//   追跡する操作の中の描画は、ここで深度への効き目を扱う（覚える・深度を上げうるなら忘れる・深度を消す命令なら忘れる）ので、その間に進んだバージョンは、引き取る。
// 答えは、いつも安全な側: 見える図形を「隠れる」とは答えない。
class CGeometryOcclusionCulling
{
public:
	explicit CGeometryOcclusionCulling( FGeometryExecution& InRun );
	// 追跡する操作の始まり（入れ子にできる。いちばん外だけが働く）。描画先・深度のバージョン・大きさを確かめ、替わっていれば、覚えた面を忘れる。
	void BeginTracked() const;
	// 追跡する操作の終わり。その間に、自分の描画が進めたバージョンを引き取る（いまの状態が深度を上げうるなら、忘れる）。
	void EndTracked() const;
	// これから描く描画（いまの状態）が、深度を上げうる（比べずに書く・逆向きの比較で書く）なら、覚えた面を忘れる。描く命令の前に呼ぶ。
	void NoteDraw() const;
	// 覚えた面を、すべて忘れる（深度を消した・覚えた面の一部を描けなかった）。
	void Forget() const;
	// ローカルの箱 [Min, Max] の中の図形が、いまの配置・カメラ・状態で、覚えた面に完全に隠れるなら、省いた数を数えて true（描かずに省いてよい）。
	// 判定できないとき（追跡の外・切ってある・影の絵を描いている・カメラが使えない）や、いまの深度の状態では隠れようがないときは false。
	bool IsHidden( const FVector3& Min, const FVector3& Max ) const;
	// いまの状態で、描いた面を覚えられるか（深度を比べて書く・偏りが 0 以下・追跡の中・覚える手間の上限の内）。重い準備（箱を求めるなど）の前に確かめる。
	bool CanAddOccluder() const;
	// 同期で記録済みの画像なし三角形を、頂点から箱を作って覚える。
	void AddSolidOccluder( const FDrawVertex3D* Vertices, int32 NumVertices, int32 Alpha ) const;
	// 描いた三角形（画像を貼らない面）を、深度を書く面として覚える。いまの状態で覚えられないとき・画面で小さすぎる（手間に見合わない）ときは、何もしない。
	// Indices が nullptr なら Vertices を 3 つずつ、そうでなければ Indices（NumIndices 個）を 3 つずつ三角形にする。Alpha は描くときのアルファ、Culling は描くときの面の除去。
	// Min・Max は、三角形を包むローカルの箱（画面での広さの見積もりに使う）。
	void AddOccluder( const FDrawVertex3D* Vertices, int32 NumVertices, const uint32* Indices, int32 NumIndices, int32 Alpha, EGeometryCulling Culling, const FVector3& Min, const FVector3& Max ) const;

private:
	// 覚えた面を使えるか（入り口・切り替え・影の絵・追跡の中・描画先の大きさ）。
	bool IsActive() const;
	// いまのワールドとカメラの、ローカルからクリップ座標への変換と、GPU との差の上限（作り置きを使う）。使えないときは nullptr。
	const FOcclusionTransform* PrepareTransform() const;

	FGeometryExecution& Run; // このSpanだけの3Dの状態と、借りた実行先。
	CGeometryViewCulling ViewCulling; // ビュー・射影の行列を、いまのカメラと描画先にそろえる役割。
	mutable FOcclusionTransform Transform; // 作り置きの変換。
	mutable FMatrix4x4 TransformWorld; // 作り置きを作ったときのワールド行列。
	mutable uint64 TransformSerial = 0; // 作り置きを作ったときの Run.ViewProjectionSerial（0 は、作り置きなし）。
};

// 遮蔽カリングが追跡する操作の範囲（作ったときに BeginTracked、壊すときに EndTracked）。
class FScopedOcclusionTracking
{
public:
	explicit FScopedOcclusionTracking( const CGeometryOcclusionCulling& InOcclusion );
	~FScopedOcclusionTracking();
	FScopedOcclusionTracking( const FScopedOcclusionTracking& ) = delete;
	FScopedOcclusionTracking& operator=( const FScopedOcclusionTracking& ) = delete;

private:
	const CGeometryOcclusionCulling& Occlusion; // 借用する窓口。
};
