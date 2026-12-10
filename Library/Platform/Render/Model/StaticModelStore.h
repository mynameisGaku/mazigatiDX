// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Render/IStaticModelSource.h"
#include "Library/Core/Collection/ArrayView.h"
#include "Library/Core/Render/StaticModelLodBinding.h"
#include "Library/Core/Interfaces/Asset/TextureBackend.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Memory/UniquePtr.h"
#include "Library/Core/Collection/Map.h"
#include "Library/Core/Thread/Mutex.h"
#include "Library/Framework/Asset/Model/Import/StaticModelDefinition.h"
#include "Library/Framework/Asset/Model/ModelCollisionTypes.h"
#include "Library/Platform/Render/Model/ModelRig.h"

// 形状と画像を共有し、個体の状態（不透明度・アニメーション・骨の上書き・表示）と登録番号を所有する。GPUに依存しない。
//   骨組み（FModelRig）を持つので、スキンつきのモデルと、アニメーションを付けたモデルは、描くときに CPU で変形した頂点を貸す。
//   動かない個体（スキンも、アニメーションも、上書きも、非表示も無い）は、共有した形状をそのまま貸す。
	//   公開の関数は排他する。描画ビューは不変形状と所有画像を保持し、更新や削除を越えて利用できる。
	//   Textures の終了前に、取得した描画ビューをすべて破棄する。
class CStaticModelStore : public IStaticModelSource
{
public:
	// 形状の割合の上限。DxLib は上限なしで、極端な値では、形が壊れる（100 で画面いっぱいに飛ぶ）。壊れた頂点を作らないために、頭打ちにする
	static constexpr float32 MaxShapeRate = 100.0f;

	// 頂点の変形を並列にするワーカーを借りる（所有しない。なければ、呼んだスレッドだけで変形する）。
	void SetJobSystem( IJobSystem* InJobs ) { Jobs = InJobs; }
	// 画像の解放先の寿命を変えないよう、所有者を複写しない。
	CStaticModelStore() = default;
	CStaticModelStore( const CStaticModelStore& ) = delete;
	CStaticModelStore& operator=( const CStaticModelStore& ) = delete;
	// 左手系のSceneを登録する。Texturesは全個体の解放まで生存させる。
	// bAllowRigがtrueなら、スキン・アニメーション・メッシュの無い（アニメーションだけの）シーンも受け付ける。
	// bBuildMeshlets が true なら、既存の形状の予算内で固定形状の三角形を小分けにする。
	// 失敗時は-1と理由を返し、読み込み途中の画像を残さない。
	int32 Create( const FImportedScene& Scene, const FString& SourcePath, ITextureBackend& Textures, FString& Error, bool bAllowRig = false, bool bBuildMeshlets = false );
	// 登録できる個体の数の上限（作った個体と、複製の合計。超えると Create / Duplicate は -1）。群衆や多数の敵を置けるように大きく（以前は 128 だった）。個体は、形状と画像を共有するので、1 体のコストは、骨の姿勢と状態だけ。
	static constexpr int32 MaxInstances = 4096;
	// 形状と画像を共有し、不透明度と骨の上書きを値でコピーした個体を作る（付けたアニメーションは引き継がない）。
	int32 Duplicate( int32 Source );
	// 固定形状の下位段を一括で登録する。重複・不正な段では変更せず、空なら解除する。
	bool SetStaticModelLods( int32 Handle, TArrayView<const FStaticModelLodBinding> Levels );
	// 最後の共有個体と描画ビューがなくなると画像も解放する。
	void Delete( int32 Handle );
	// 全個体を解放する。登録番号は再利用しない。
	void Reset();
	// 登録中の個体数。
	int32 Num() const;
	// 所有付きの不変形状を返す（動く個体は、いまのポーズで変形した頂点）。
	bool GetStaticModelDrawView( int32 Handle, FStaticModelDrawView& Out ) override;
	// GPU スキニングのビュー（骨の変形の前の頂点と、骨の行列）。GPU でスキニングできない個体は false（出力を保つ）。
	bool GetStaticModelSkinnedDrawView( int32 Handle, FStaticModelDrawView& Out ) override;
	// 描くときの配置（3 x 4。FDrawModelData::M と同じ並び）を覚える（フレームのワールド行列・位置に使う）。
	bool SetStaticModelPlacement( int32 Handle, const float32 ( &Matrix )[12] ) override;
	// 付けたアニメーションの時間（30 = 1 秒）・割合・骨ごとの割合。付けていない番号は false。
	bool SetStaticModelAnimTime( int32 Handle, int32 AttachIndex, float32 Time ) override;
	bool SetStaticModelAnimRate( int32 Handle, int32 AttachIndex, float32 Rate ) override;
	bool SetStaticModelAnimFrameRate( int32 Handle, int32 AttachIndex, int32 Frame, float32 Rate, bool bIncludeChildren ) override;
	// 借用画像番号を含む面データをコピーする。失敗時は出力を保つ。
	bool GetSurface( int32 Handle, FStaticModelSurfaceData& Out ) const;
	// 準備済みの不変定義。登録の追加・変更・削除前に借用を終える。
	const FStaticModelDefinition* GetDefinition( int32 Handle ) const;
	// 有効な個体の不透明度を返す。
	bool GetOpacity( int32 Handle, float32& Out ) const;
	// 0〜1の有限値だけを設定する。失敗時は元の値を保つ。
	bool SetOpacity( int32 Handle, float32 Opacity );
	// 個体が共有する形状のメモリ推定。画像は含めない。
	int64 EstimateBytes( int32 Handle ) const;

	//-------------------------------------------------------------------------
	// アニメーション・骨（IModelBackend の対応する窓口が使う）
	//-------------------------------------------------------------------------
	int32 GetAnimCount( int32 Handle ) const;
	FString GetAnimName( int32 Handle, int32 AnimIndex ) const;
	// 長さ（30 = 1 秒の単位）。無ければ 0
	float32 GetAnimLength( int32 Handle, int32 AnimIndex ) const;
	// Source のクリップ AnimIndex を、Handle に付ける（骨は名前で結びつける）。付けられなければ -1
	int32 AttachAnim( int32 Handle, int32 AnimIndex, int32 Source );
	void DetachAnim( int32 Handle, int32 AttachIndex );
	// アニメーションを付けずに、クリップ Source / AnimIndex の、骨 Frame（Handle のノードの番号）の Time（30 = 1 秒）の行列を、名前で結びつけて求める
	bool SampleAnimFrameLocal( int32 Handle, int32 AttachIndex, int32 Frame, float32 Time, FMatrix4x4& Out ) const;
	// 骨の行列（いまのポーズ）。ワールドは、描いたときの配置を掛けた値
	bool GetFrameMatrix( int32 Handle, int32 Frame, bool bWorld, FMatrix4x4& Out );
	bool GetFramePosition( int32 Handle, int32 Frame, float32 ( &Out )[3] );
	// 骨の「親から見た行列」の上書き
	bool GetFrameOverride( int32 Handle, int32 Frame, bool& bOutOverridden, FMatrix4x4& Out ) const;
	bool SetFrameOverride( int32 Handle, int32 Frame, const FMatrix4x4& Local );
	bool ClearFrameOverride( int32 Handle, int32 Frame );
	// 骨（子も含めて）・メッシュの表示
	bool GetFrameVisible( int32 Handle, int32 Frame, bool& bOut ) const;
	bool SetFrameVisible( int32 Handle, int32 Frame, bool bVisible );
	bool GetMeshVisible( int32 Handle, int32 Mesh, bool& bOut ) const;
	bool SetMeshVisible( int32 Handle, int32 Mesh, bool bVisible );
	// 元のメッシュ Mesh（フレーム Frame の中）が、いま描かれるか（メッシュ自身と、親までのフレームの表示を合わせる）。
	bool GetMeshDrawn( int32 Handle, int32 Mesh, int32 Frame, bool& bOut ) const;
	// メッシュの中身（頂点と三角形）。Mesh は元のメッシュの番号で、-1 なら全部。bCurrentPose が true なら、いまの姿勢（アニメーション・骨の上書きを含む）の位置、false なら読み込んだままの位置。
	// 番号が範囲の外・メッシュが無いときは false（Out は変えない）。頂点は、使う頂点だけを、元の並びで入れる。
	bool GetMeshData( int32 Handle, int32 Mesh, bool bCurrentPose, FModelMeshData& Out );
	// 骨組みのあるモデルか（形状の無い、アニメーションだけのモデルも）
	bool HasRig( int32 Handle ) const;
	// 形状（モーフ）の割合。形状の番号は FModelStructure::Shapes の番号。骨組みの無いモデル・範囲の外の番号・NaN の割合は false。
	// 負の割合は 0 に、MaxShapeRate を超える割合は MaxShapeRate に寄せる。1 を超える割合は、位置のずれを延ばして足す（DxLib の MV1SetShapeRate と同じ）
	// 同じ値を設定し直しても、ポーズは変わらない（毎フレーム設定しても、頂点を作り直さない）
	bool GetShapeRate( int32 Handle, int32 Shape, float32& Out ) const;
	bool SetShapeRate( int32 Handle, int32 Shape, float32 Rate );

	//-------------------------------------------------------------------------
	// 当たり判定（モデルの手元の座標。置き場所を含まない）
	//   準備したときの形（いまのポーズで変形した頂点。非表示のメッシュも含む）を写しておき、それに問い合わせる。
	//   準備していなければ、最初の問い合わせのときに準備する。準備し直すまで、形は変わらない。
	//-------------------------------------------------------------------------
	bool PrepareCollision( int32 Handle );
	// From から To への線分が、最初に当たる三角形。当たらなければ false
	bool Raycast( int32 Handle, const FVector3& From, const FVector3& To, FModelHit& Out );
	// 球と重なる三角形をすべて（Distance は、球の中心から三角形のいちばん近い点まで）
	bool OverlapSphere( int32 Handle, const FVector3& Center, float32 Radius, TArray<FModelHit>& Out );

	//-------------------------------------------------------------------------
	// 材質の色（個体ごとに上書きできる。描画に反映するのは拡散色（Diffuse）だけ）
	//-------------------------------------------------------------------------
	bool GetMaterialColors( int32 Handle, int32 Material, FModelMaterialColors& Out ) const;
	bool SetMaterialColors( int32 Handle, int32 Material, const FModelMaterialColors& Colors );
private:
	struct FResource;
	// 軸に平行な箱（視野の外の判定に使う）。頂点がすべて有限のときだけ有効。
	struct FBounds
	{
		float32 Min[3] = { 0.0f, 0.0f, 0.0f };
		float32 Max[3] = { 0.0f, 0.0f, 0.0f };
		bool bValid = false;
	};
	// GPU スキニングの共有メッシュ（骨の変形の前の頂点と、見えている範囲の添字・材質範囲）。公開後は変更しない。
	struct FSkinGeometry
	{
		TSharedPtr<const FResource> Resource; // 個体専用の形状から、元の骨と画像を保持する。元の資源が所有する既定形状では空。
		TArray<FDrawVertex3D> Vertices; // 骨の変形の前の頂点（形状を足したもの）。
		TArray<uint32> Indices; // 見えている範囲の添字。
		TArray<FStaticModelDrawSection> Sections; // 見えている範囲。
		TArray<FBounds> BoneBounds; // 骨の行列ごとに、その骨が効く（重みが 0 より大きい）頂点の、骨の変形の前の箱（骨の行列の数だけ。効く頂点が無い骨は無効）。
		bool bBoneBoundsValid = false; // BoneBounds が使える（すべての頂点が有限で、骨の番号が範囲の中）。
	};
	// 形状は登録時に完成し、以降は書き換えない（GPU スキニングの既定の形状だけ、最初に必要になったとき作る）。
	struct FResource
	{
		// 途中の読み込み失敗でも、取得済みの画像を戻す。
		~FResource();
		FStaticModelDefinition Definition; // 面データとフレーム情報。
		TArray<FDrawVertex3D> Vertices; // 共通描画向けの頂点（基準の姿。スキンつきは、基準の姿に変形した値）。
		FBounds Bounds; // Vertices の箱（視野の外の判定に使う）。
		TArray<FStaticModelDrawSection> Sections; // 共通描画向けの材質範囲。
		TUniquePtr<FStaticModelMeshletData> MeshletData; // 固定形状を借りるビューと同じ所有権で保持する小分けデータ。
		TArray<int32> OwnedTextures; // 最後の個体まで所有する画像。
		ITextureBackend* TextureBackend = nullptr; // 所有画像の解放先。
		int64 Bytes = 0; // 形状のメモリ推定。
		TSharedPtr<const FModelRig> Rig; // 骨組み（骨・スキン・クリップ）。
		TArray<FModelVertexSource> VertexSources; // Vertices と同じ並びの、元のメッシュと頂点。
		bool bHasSkin = false; // スキンつきのメッシュがある（必ず、変形した頂点で描く）。
		TArray<FDrawVertex3D> RestVertices; // スキンつきのとき、骨の変形の前（メッシュの座標）の頂点。GPU スキニングの基準。
		TArray<FStaticModelSkinVertex> SkinVertices; // RestVertices と同じ並びの、骨と重み。
		TArray<int32> PaletteBase; // メッシュごとの、骨の行列の並びの先頭。
		int32 NumPaletteBones = 0; // 骨の行列の数。
		bool bGpuSkin = false; // GPU でスキニングできる（影響は 4 つまで・骨の行列は MaxStaticModelSkinBones 個まで）。
		TSharedPtr<const FSkinGeometry> DefaultSkinGeometry; // 形状の割合も非表示も無い個体が共有する、GPU スキニングの形状（同じモデルの個体は、GPU のメッシュを共有する）。
		uint64 Id = 0; // 形状の識別（GPU の共有メッシュの鍵。解放後も再利用しない）。
	};
	// 公開後は変更しない描画用の形状。画像を所有する元の資源も保持する。
	struct FDrawSnapshot
	{
		TSharedPtr<const FResource> Resource; // 所有画像の寿命を形状と揃える。
		TArray<FDrawVertex3D> Vertices; // このポーズの頂点。
		TArray<uint32> Indices; // このポーズの参照順。
		TArray<FStaticModelDrawSection> Sections; // このポーズの材質範囲。
		FBounds Bounds; // このポーズの、すべての頂点（非表示の範囲の頂点も含む）の箱。
	};
	// 個体ごとのポーズと、変形した頂点。
	struct FInstanceRig
	{
		FModelPose Pose;
		TArray<FMatrix4x4> Local;
		TArray<FMatrix4x4> Global;
		TSharedPtr<const FSkinGeometry> SkinGeometry; // この個体だけの GPU スキニングの形状（形状の割合・非表示が既定でないとき）。
		uint64 SkinGeometryVersion = 0; // SkinGeometry を作ったときの Pose.GeometryVersion。
		TSharedPtr<TArray<float32>> SkinPalette; // 骨の行列（3 つの float4 × 骨）。骨が動くたびに、作り直す。
		uint64 SkinPaletteVersion = 0; // SkinPalette を作ったときの Pose.Version。
		FBounds SkinBounds; // いまの骨の行列で動かした、GPU スキニングの形状の箱。
		uint64 SkinBoundsKey = 0; // SkinBounds を作ったときの、形状の鍵・版と、骨の行列の版（どれかが変わったら、作り直す）。
		uint64 SkinBoundsVersion = 0;
		uint64 SkinBoundsPaletteVersion = 0;
		uint64 MorphedVersion = ~0ull; // Morphed を作ったときの Pose.ShapeVersion。
		TArray<TArray<FVector3>> Morphed; // 形状の割合を足した、メッシュごとの基準の位置（触られないメッシュは空）。PoseVersion のときの値。
		uint64 PoseVersion = 0; // Local / Global を作ったときの Pose.Version。
		uint64 BuiltVersion = 0; // 描画用の形状を作ったときの Pose.Version。
		TSharedPtr<const FDrawSnapshot> DrawSnapshot; // 次の構築まで共有する不変の描画用コピー。
		TArray<FModelMaterialColors> MaterialColors; // 個体ごとの材質の色（上書きしたものだけ有効）。
		TArray<uint8> bMaterialSet;
	};
	// 準備したときの形の三角形。
	struct FCollisionTriangle
	{
		FVector3 P[3];
		FVector3 Normal; // 頂点の法線の向きに揃えた、三角形の向き。
		FVector3 Min, Max;
		int32 Frame = -1;
		int32 Material = -1;
		int32 Triangle = -1; // フレームの中での三角形の番号。
	};
	struct FCollision
	{
		TArray<FCollisionTriangle> Triangles;
	};
	// 形状の共有と個体別の値を分ける。
	struct FInstance
	{
		TSharedPtr<FResource> Resource; // 個体間で共有する不変形状。
		float32 Opacity = 1; // この個体だけの不透明度。
		TSharedPtr<const TArray<FStaticModelLodLevel>> LodLevels; // 複製間で共有し、差し替え後も取得済みのビューは古い段を保持する。
		TSharedPtr<FInstanceRig> Rig; // この個体だけのポーズ（共有しない）。
		TSharedPtr<FCollision> Collision; // 準備した当たり判定（共有しない）。
	};
	// 以下は、排他を取った中でだけ呼ぶ。
	FInstance* FindInstance( int32 Handle );
	const FInstance* FindInstance( int32 Handle ) const;
	// 個体の現在の描画が、変形・非表示・材質の上書きのない共有形状を使えるか。
	bool UsesRigidGeometry( const FInstance& Instance ) const;
	// 個体の不透明度と固定形状を所有付きのビューに格納する。下位段は含めない。
	static FStaticModelDrawView MakeRigidView( const FInstance& Instance );
	void EnsurePose( FInstance& Instance );
	bool IsHidden( const FInstance& Instance, int32 SourceMesh, int32 SourceFrame ) const;
	bool NeedsDeform( const FInstance& Instance ) const;
	// 形状の割合も非表示も、どれも既定（0・表示）か。
	bool IsDefaultGeometry( const FInstance& Instance ) const;
	// 見えている材質範囲の添字と範囲を作る（非表示の範囲は、除く）。
	void CollectVisibleSections( const FInstance& Instance, TArray<uint32>& OutIndices, TArray<FStaticModelDrawSection>& OutSections ) const;
	// GPU スキニングの形状を作る。bKeepModelAlive は、元の資源がこの形状を所有しない個体専用の場合に指定する。
	TSharedPtr<const FSkinGeometry> MakeSkinGeometry( const FInstance& Instance, bool bKeepModelAlive ) const;
	void BuildDeformed( FInstance& Instance );
	// 頂点の箱を求める。頂点が無い・有限でない値があるときは、無効の箱。
	static FBounds MakeBounds( const FDrawVertex3D* Vertices, int32 NumVertices );
	// Geometry の頂点を、骨ごとの箱に分ける（骨の変形の前）。重みが 0 より大きい枠の骨だけ。範囲の外の骨・有限でない頂点があれば、使えない印のまま。
	static void MakeBoneBounds( FSkinGeometry& Geometry, const TArray<FStaticModelSkinVertex>& Skin, int32 NumBones );
	// 骨ごとの箱を、骨の行列（3 つの float4 × 骨）で動かして重ねた箱。骨の変形は、重みの合計 1 の足し合わせなので、動かした頂点は、必ず、この箱の中。
	static FBounds MoveBoneBounds( const FSkinGeometry& Geometry, const float32* Palette, int32 NumBones );
	// 箱を、描画ビューへ書く（無効なら、使えない印）。
	static void WriteBounds( const FBounds& Bounds, FStaticModelDrawView& Out );
	// 非表示を除かない、いまの姿の頂点（当たり判定の準備に使う）。
	void GetFullVertices( FInstance& Instance, TArray<FDrawVertex3D>& Out );
	bool EnsureCollision( FInstance& Instance );

	IJobSystem* Jobs = nullptr; // 多い頂点の変形を、並列にするためのワーカー（なければ、呼んだスレッドだけで変形する）。
	mutable FMutex Lock; // 描画の実行スレッドとゲームのスレッドの両方から呼ばれる。
	TMap<int32, FInstance> Instances; // 登録番号から個体への表。
	// 形状の寿命を延ばさずに、登録時に確定した容量を追跡する。
	struct FResourceBudget
	{
		TWeakPtr<const FResource> Resource; // 実体を参照せず、生存しているかだけを調べる。
		int64 Bytes = 0; // 固定形状と任意の meshlet に割り当てた量。
	};
	TArray<FResourceBudget> RegisteredResources; // 下位段・描画ビューからだけ参照される形状も解放まで予算に数える。
	int32 NextHandle = 0; // 解放後も再利用しない登録番号。
	uint64 NextResourceId = 1; // 解放後も再利用しない形状の識別。
};
