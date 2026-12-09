// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/Map.h"
#include "Library/Core/Collection/String.h"
#include "Library/Core/Interfaces/Render/IGraphicsPipelineResources.h"
#include "Library/Core/Interfaces/Render/IRenderBufferResources.h"
#include "Library/Core/Interfaces/Render/IRenderGeometry3D.h"
#include "Library/Core/Render/ForwardMeshDraw.h"
#include "Library/Core/Render/ForwardMeshInstance.h"
#include "Library/Platform/Render/Texture/TextureAssetStore.h"

//=============================================================================
// CDX12ForwardMeshRenderer
//   Forward の、GPU が変換と光を計算する描画（R2）。共有のメッシュ（頂点と添字）を、GPU のバッファに 1 度だけ置いて（MeshKey）、
//   個体ごとの行列・光・不透明度（定数）だけを替えて描く。同じメッシュの複数の個体は、バッファを共有する。
//   ・頂点シェーダーが、クリップ座標への変換と、頂点ごとの光（画素ごとの光と同じ式）を計算する（法線は、ワールドの逆行列の転置で変換する）。
//   ・ピクセルシェーダーは、頂点の色（と、あれば画像）を出す。深度・表裏・合成・画像の外側は、描画の状態から、パイプラインを分けて作る。
//   ・メッシュは、使われなくなったら（一定の描画のあいだ呼ばれない）、GPU の完了後に手放す。置いてある量の上限を超えたら、古いものから手放す。
//   GPU スキニング（FForwardMeshDraw の SkinVertices があるとき）: 頂点は骨の変形の前の姿で置き（版は、骨の動きでは変わらない）、頂点ごとの骨と重みを構造化バッファ（t2）、
//   骨の行列を定数（b1）で渡して、頂点シェーダーが変形する。パイプラインは、スキニングの有無で分ける。
//   描画 API の型は、このクラスの中に閉じる（窓口は IShaderDrawSource::DrawForwardMesh）。ゲームスレッドから使う。
//   できないこと（false を返して、呼び出し側が CPU の経路で描く）: マスク・異方性・深度の偏り・縦横で違う画像の外側・反転 / 乗算アルファの合成・頂点が 65536 を超えるメッシュ。
//=============================================================================
class CDX12ForwardMeshRenderer
{
public:
	// GPU スキニングの骨の行列の定数は、骨の数を SkinBoneTierSize 個ずつの段階に切り上げた大きさで渡す（Faputa の 79 個なら 96 個ぶん = 4.5 KB。以前は、いつも 256 個ぶん = 12 KB で、描画ごとの転送が、骨の少ないモデルの群衆の上限になっていた）。
	static constexpr int32 SkinBoneTierSize = 32;
	static constexpr int32 NumSkinBoneTiers = MaxStaticModelSkinBones / SkinBoneTierSize;
	// 骨の数から、段階の番号（1〜NumSkinBoneTiers）。範囲の外は 0。
	static int32 GetSkinBoneTier( int32 NumBones );

	CDX12ForwardMeshRenderer() = default;
	CDX12ForwardMeshRenderer( const CDX12ForwardMeshRenderer& ) = delete;
	CDX12ForwardMeshRenderer& operator=( const CDX12ForwardMeshRenderer& ) = delete;

	// 窓口を借りる。借用先は Shutdown まで生き続けること。
	void Initialize( IGraphicsPipelineResources* InPipelines, IRenderBufferResources* InBuffers, CTextureAssetStore* InTextures );
	// 標準見た目の 3D の区間（Docs/R7_COLOR_SPACE.md）へ描く版を作るか。描く前に決める
	void SetSceneLinear( bool bEnabled ) { bSceneLinear = bEnabled; }
	// 不変の骨の行列を同じ記録区間で共有する（通常の描画を比較するための切り替え）。
	void SetSharedSkinPalettes( bool bEnabled ) { bSharedSkinPalettes = bEnabled; }
	// 置いたメッシュとパイプラインを手放す（GPU の完了を待つのは、所有者）。
	void Shutdown();
	// 共有メッシュまたはフレームの転送領域から1回描く。使えない条件・GPU拒否時はfalse（何も描かない）。
	bool Draw( const FForwardMeshDraw& Draw, IRenderGeometry3D& Geometry );
	// 同じ不透明範囲の個体を一度に描く。非対応や記録できない場合は何も描かず false を返す。
	bool DrawInstances( const FForwardMeshDraw& Draw, TArrayView<const FForwardMeshInstance> Instances, IRenderGeometry3D& Geometry );
	// GPU に置いてあるメッシュの数。
	int32 GetNumMeshes() const { return Meshes.Num(); }
	// GPU に置いてあるメッシュのバイト数。
	uint64 GetMeshBytes() const { return TotalBytes; }

private:
	struct FMesh
	{
		FBufferResourceHandle Vertices;
		FBufferResourceHandle Indices;
		FBufferResourceHandle Skin;   // GPU スキニングのメッシュだけ: 頂点ごとの骨と重み（構造化バッファ。Vertices と同じ並び）。
		uint64 Version = 0;
		int32 NumVertices = 0;
		int32 NumIndices = 0;
		int32 NumBones = 0;           // GPU スキニングのメッシュだけ: 骨の行列の数（骨の番号は、これより小さいと確かめてある）。
		uint64 Bytes = 0;
		uint64 LastUsed = 0;   // 最後に使った描画の通し番号。
	};

	bool BuildShaders();
	// 個体の上限が 2 の Tier 乗の版を、初めて使うときに作る。色空間の版ごとに持つ。
	bool BuildInstancedShader( int32 Tier, bool bLinear );
	// 現在の画像が全ミップで不透明と確認できる場合だけ true。無効な番号や未確認の画像は false。
	bool IsTextureOpaque( int32 Texture ) const;
	// 通常の個体または同じ範囲の個体群を事前検査し、一度に記録する。
	bool DrawInternal( const FForwardMeshDraw& Draw, IRenderGeometry3D& Geometry, const FForwardMeshInstance* Instances, int32 NumInstances, int32 InstanceTier );
	// GPU スキニングの頂点シェーダー（骨の数の段階 Tier = 1〜NumSkinBoneTiers。bDepth なら、影の絵へ深度だけを書く方）を、初めて使うときに作る（作るのに時間がかかるので、使う分だけ）。
	bool BuildSkinnedShader( int32 Tier, bool bDepth );
	// GPU スキニングの頂点シェーダーの、標準見た目の 3D の区間の版（Tier = 1〜NumSkinBoneTiers）。作れないときは空。
	const TArray<uint8>& GetSceneSkinnedVertexCode( int32 Tier );
	// 頂点・添字を GPU に置く（版が同じなら、置いてあるものを使う）。置けなければ nullptr。
	const FMesh* AcquireMesh( const FForwardMeshDraw& Draw );
	void ReleaseMesh( FMesh& Mesh );
	// 使われていないメッシュと、上限を超えたぶんを手放す。
	void Purge( uint64 Keep );
	// OutScene は、標準見た目の 3D の区間で使う版（作らないときは無効）
	FGraphicsPipelineHandle GetPipeline( const FForwardMeshDraw& Draw, bool bTextured, bool bReceive, ERenderTargetColorFormat TargetFormat, EComputeTextureFormat TextureFormat, FGraphicsPipelineHandle& OutScene, int32 InstanceTier );

	IGraphicsPipelineResources* Pipelines = nullptr;
	IRenderBufferResources* Buffers = nullptr;
	CTextureAssetStore* Textures = nullptr;
	TMap<uint64, FMesh> Meshes;
	TMap<FString, FGraphicsPipelineHandle> PipelineCache;   // 鍵は、状態と画像の有無
	TMap<FString, FGraphicsPipelineHandle> ScenePipelineCache;   // 同じ鍵の、標準見た目の 3D の区間で使う版（作らない組み合わせは入れない）
	// 直前の GetPipeline の入力（鍵の文字列に入れる値と同じ並び）と答え。同じ入力が続くとき、描画のたびに文字列の鍵を作らずに答える。
	static constexpr int32 NumPipelineInputs = 20;
	int32 LastPipelineInputs[NumPipelineInputs] = {};
	FGraphicsPipelineHandle LastPipelineHandle;
	FGraphicsPipelineHandle LastSceneHandle;   // 直前の答えの、区間用の版
	bool bLastPipelineValid = false;
	TArray<uint8> VertexCode;
	// 個体の定数を 2・4・8・16・32・64 個ぶんに切り上げ、転送範囲を絞る。
	static constexpr int32 NumInstanceTiers = 6;
	static_assert( ( 1 << NumInstanceTiers ) == FForwardMeshInstance::MaxInstances );
	TArray<uint8> InstancedVertexCode[NumInstanceTiers]; // 互換見た目用の頂点シェーダー。
	TArray<uint8> SceneInstancedVertexCode[NumInstanceTiers]; // 線形の光を使う頂点シェーダー。
	bool bInstancedTried[NumInstanceTiers] = {}; // 互換見た目用のコンパイルを試みたか。
	bool bSceneInstancedTried[NumInstanceTiers] = {}; // 線形の光を使う版のコンパイルを試みたか。
	TArray<uint8> PixelCode;
	TArray<uint8> TexturedPixelCode;
	TArray<uint8> ShadowPixelCode;           // 影を受ける描画（画像なし）。
	TArray<uint8> ShadowTexturedPixelCode;   // 影を受ける描画（画像あり）。
	TArray<uint8> ScenePixelCode[4];         // 上の 4 つの、標準見た目の 3D の区間で使う版（画像なし・画像あり・影・影と画像。作れなければ空）。
	TArray<uint8> SceneVertexCode;           // 頂点シェーダーの、標準見た目の 3D の区間で使う版（光を線形の光で計算する。作れなければ空）。
	bool bSceneLinear = false;               // 標準見た目の 3D の区間へ描く版を作るか。
	bool bSharedSkinPalettes = false;        // 骨の行列そのものを、所有権つきの不変な定数として渡すか。
	TArray<uint8> DepthVertexCode;           // 影の絵へ深度だけを書く描画の頂点シェーダー。
	TArray<uint8> DepthPixelCode;            // 同じく、ピクセルシェーダー。
	// GPU スキニングの頂点シェーダー（骨の行列で、頂点を変形してから、ForwardVS と同じ計算）と、影の絵へ深度だけを書く頂点シェーダー。骨の数の段階（SkinBoneTierSize 個ずつ）ごとに 1 つ。使う段階だけ、初めて使うときに作る。
	TArray<uint8> SkinnedVertexCode[NumSkinBoneTiers];
	TArray<uint8> SkinnedDepthVertexCode[NumSkinBoneTiers];
	bool bSkinnedTried[NumSkinBoneTiers] = {};
	bool bSkinnedReady[NumSkinBoneTiers] = {};
	bool bSkinnedDepthTried[NumSkinBoneTiers] = {};
	bool bSkinnedDepthReady[NumSkinBoneTiers] = {};
	TArray<uint8> SceneSkinnedVertexCode[NumSkinBoneTiers]; // GPU スキニングの頂点シェーダーの、標準見た目の 3D の区間の版（使う段階だけ、初めて使うときに作る）。
	bool bSceneSkinnedTried[NumSkinBoneTiers] = {};
	bool bSceneSkinnedReady[NumSkinBoneTiers] = {};
	TArray<float32> PaletteScratch;          // 骨の行列を、シェーダーの定数の大きさ（骨の数の段階に揃える）で渡すための作業領域。
	bool bShadersTried = false;
	bool bShadersReady = false;
	uint64 Clock = 0;        // 描いた回数。
	uint64 TotalBytes = 0;   // 置いてあるメッシュのバイト数。
};
