// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Map.h"
#include "Library/Framework/Material/MaterialGraph.h"

//=============================================================================
// マテリアルの中間表現（IR）
//   グラフを、型のついた、1 つずつの計算（命令）の並びにしたもの。バックエンドに依らない。HLSL にする（MaterialHlsl）・CPU で評価する
//   （MaterialEval。テストやエディタのノードのプレビュー用）は、この表現から行う。
//   命令は、前の命令の結果（番号）だけを使う（SSA）。出口（Outputs）は、出力ピンごとの、命令の番号。
//=============================================================================
enum class EMaterialOp : uint8
{
	Const,       // Constant の値
	Param,       // パラメーター（Slot = Params の番号）
	Input,       // ドメインの入力（Sub = EMaterialInput）
	Unary,       // 1 つの値の計算（Sub = EMaterialUnary。A）
	Binary,      // 2 つ（Sub = EMaterialBinary。A, B）
	Ternary,     // 3 つ（Sub = EMaterialTernary。A, B, C）
	Splat,       // Float を、Type の成分の数に広げる（A）
	Append,      // A と B を並べる
	Mask,        // A から、Swizzle の成分を取り出す
	Sample,      // 画像を読む（Slot = Textures の番号、A = UV）。Float4
	SceneDepth,  // シーンの深度（Slot = Textures の番号、A = UV）。カメラからの距離（Float）
	Noise,       // 値のノイズ（A = UV）。Float
	Noise3D,     // 3次元ノイズ（A = 位置、B = 層（Octaves, Lacunarity, Gain）。B が無ければ 1 層）。Float
	Noise3DNormal, // 3次元ノイズの勾配からワールド法線を作る（A = 位置、B = 強さ、C = 層。C が無ければ 1 層）。
	LocalNormalToWorld, // 局所法線をワールド法線へ変換する（A = 法線）。
	SampleTiled, // 繰り返し前の座標からミップを選んで画像を読む（A = UV）。
	TravelingWaves, // 進む波の和（A = 位置と時刻、B = 振幅・波長・折れ具合・速さ、C = 向き・広がり・頂点の間隔、D = 上の向き）。Float3
	GlassTransmission // A=法線、B=色、C=IOR・厚み・色の基準距離・粗さ、D=球の半径。
};

enum class EMaterialInput : uint8
{
	Uv,
	Time,
	Size,
	Hover,
	Press,
	Value,
	Enabled,
	VertexColor,
	WorldPosition,
	WorldNormal,
	CameraVector,
	ParticleLife,
	ParticleAge,
	ParticleRandom,
	ParticleSpeed,
	WorldTangent,    // Surface: 面に沿った向き（UV の U が増える向き。法線に垂直）
	WorldBitangent,  // Surface: 面に沿った向き（UV の V が増える向き。法線に垂直）
	LocalPosition,   // Surface: 個体の配置前の位置。
	LocalNormal,     // Surface: 個体の配置前の法線。
	OpaqueThickness  // Surface: この面から、視線の先にある不透明な物までの長さ（ワールドの長さ。深度の画像が無ければ Far）
};

enum class EMaterialUnary : uint8
{
	Abs,
	Saturate,
	OneMinus,
	Negate,
	Sin,
	Cos,
	Frac,
	Floor,
	Ceil,
	Sqrt,
	Length,
	Normalize
};

enum class EMaterialBinary : uint8
{
	Add,
	Subtract,
	Multiply,
	Divide,
	Min,
	Max,
	Power,
	Mod,
	Step,
	Dot,
	Distance
};

enum class EMaterialTernary : uint8
{
	Lerp,
	Clamp,
	SmoothStep
};

struct FMaterialInstruction
{
	EMaterialOp Op = EMaterialOp::Const;
	EMaterialValueType Type = EMaterialValueType::Float;
	uint8 Sub = 0;                 // Input / Unary / Binary / Ternary の種類
	int32 A = -1;
	int32 B = -1;
	int32 C = -1;
	int32 D = -1;                  // 4 つめの値（TravelingWaves の上の向き）
	int32 Slot = -1;
	int32 Node = -1;               // 元のノード（診断・エディタのプレビュー用。展開で増えた命令は、元のノード）
	FVector4 Constant = FVector4( 0.0f, 0.0f, 0.0f, 0.0f );
	uint8 Swizzle[4] = { 0, 1, 2, 3 };
	int32 NumSwizzle = 0;
};

// パラメーターの置き場所（g_Params[Index]。Float・Float2・Float3 も、4 つ組 1 つを使う）
struct FMaterialParamSlot
{
	FString Name;
	FString ParameterCollection;            // 空でなければ、そのコレクションの値を読む
	EMaterialValueType Type = EMaterialValueType::Float;
	int32 Index = 0;
	FVector4 Default = FVector4( 0.0f, 0.0f, 0.0f, 0.0f );
	bool bColor = false;
	// 調整する人への情報（パラメーターのノードの Group・Description・Range。同じ名前のノードが複数あれば、最初に情報を持つもの）
	FString Group;
	FString Description;
	FVector2 Range = FVector2( 0.0f, 0.0f );
	bool IsFromParameterCollection() const { return !ParameterCollection.IsEmpty(); }
	bool HasRange() const { return Range.y > Range.x; }
};

enum class EMaterialTextureSource : uint8
{
	Parameter,     // 画像のパラメーター
	SceneColor,    // PostProcess: シーンの色
	SceneDepth     // PostProcess: シーンの深度
};

struct FMaterialTextureSlot
{
	FString Name;
	FString DefaultPath;
	EMaterialTextureSource Source = EMaterialTextureSource::Parameter;
	int32 Register = 0;            // HLSL の t レジスタ（0 から連続）
	ETextureMipMode MipMode = ETextureMipMode::Color; // 既定画像の縮小段の作り方。
};

struct FMaterialOutputValue
{
	FString Pin;
	EMaterialValueType Type = EMaterialValueType::Float;
	int32 Value = -1;              // 命令の番号
};

// Substrate の層（SubstrateSlab のピン）の並び。FMaterialSubstrateSlab::Fields の番号
namespace NMaterialSlabField
{
	enum : int32
	{
		BaseColor,
		F0,
		Roughness,
		Metallic,
		Emissive,
		Opacity,
		ClearCoat,
		ClearCoatRoughness,
		Subsurface,
		Anisotropy,
		ThinFilm,
		Normal,
		Num
	};

	// 出力の名前（"BaseColor" など）。範囲の外は、空
	const char* GetName( int32 Field );
}

// 陰影を、別々に計算する層 1 つ（フルの評価）。値は、命令の番号
struct FMaterialSubstrateSlab
{
	int32 Fields[NMaterialSlabField::Num] = {};
	int32 Weight = -1;             // 混ぜるときの重み（Float。SubstrateMix だけなら、全部の層で、足して 1。SubstrateLayer の上下の層は、それぞれが 1 まで）
	int32 Throughput = -1;         // 上に重なった層を通り抜けて、この層が見える割合（Float3。-1 は、1 = 上に何も無い）
	int32 DiffuseScale = -1;       // この層の中で散らばる光の割合（Float3。-1 は、1。下の層へ抜ける分だけ、減る）
};

struct FMaterialProgram
{
	EMaterialDomain Domain = EMaterialDomain::UI;
	EMaterialShading Shading = EMaterialShading::Unlit;
	TArray<FMaterialInstruction> Code;
	TArray<FMaterialOutputValue> Outputs;
	TArray<FMaterialParamSlot> Params;
	TArray<FMaterialTextureSlot> Textures;
	TMap<int32, int32> NodeValues;             // ノードの番号 → そのノードの値の命令の番号（Slab のノードは、無い）
	TArray<FMaterialDiagnostic> Diagnostics;
	bool bValid = false;                       // エラーなく作れた
	bool bCustomHlsl = false;                  // HLSL の直指定（Code は空。パラメーター・画像の置き場だけがある）
	// 負なら通常の出力。0以上なら画素シェーダーで不透明度を検査する。
	float32 OpacityCutoff = -1.0f;
	bool bUsesSceneDepth = false;
	// Surface: 後ろの不透明な物までの距離（OpaqueThickness）を読む（深度の画像 CMaterialSceneDepth を、マテリアルの画像のあと（環境マップ・影のマップの次）に置く）
	bool bUsesOpaqueDepth = false;
	bool bUsesGlassTransmission = false; // 不透明シーンのHDR色と深度を読む。
	// Surface: 頂点を動かす（出力 WorldPositionOffset をつないだ）。そのマテリアルだけの頂点シェーダーを作り、パラメーターを頂点シェーダーにも置く
	bool bUsesWorldPositionOffset = false;
	// 光を、フルのモデル（MaterialSubstrate.h）で計算する（バックエンドの能力から。Surface の DefaultLit と Substrate。false なら、簡略版で、Outputs の値だけを使う）
	bool bFullSubstrate = false;
	// フルの評価で、陰影を別々に計算する層（1〜NMaterialSubstrate::MaxSlabs。DefaultLit は、いつも 1 つ）
	TArray<FMaterialSubstrateSlab> SubstrateSlabs;

	const FMaterialOutputValue* FindOutput( const FString& Pin ) const
	{
		for ( int32 Index = 0; Index < Outputs.Num(); ++Index )
		{
			if ( Outputs[Index].Pin == Pin )
			{
				return &Outputs[Index];
			}
		}
		return nullptr;
	}

	const FMaterialParamSlot* FindParam( const FString& Name ) const
	{
		for ( int32 Index = 0; Index < Params.Num(); ++Index )
		{
			if ( Params[Index].Name == Name && !Params[Index].IsFromParameterCollection() )
			{
				return &Params[Index];
			}
		}
		return nullptr;
	}
};

// 頂点シェーダーで計算する出力（WorldPositionOffset）の決まり
namespace NMaterialVertexStage
{
	// 頂点を動かしたあとの法線を、面に沿ってずらして求めるときの長さ（配置前の局所の長さ）。HLSL の MAT_VERTEX_NORMAL_STEP
	constexpr float32 NormalStep = 0.01f;

	// 頂点シェーダーで計算できる命令か（画像・シーンの深度・後ろの物までの長さ・画素の大きさを使う命令は、画素シェーダーだけ）
	bool CanEvaluate( const FMaterialInstruction& Instruction );

	// Value の値を作るのに要る命令に、印を付ける（命令の番号ごと。Value 自身も含む）
	void MarkDependencies( const FMaterialProgram& Program, int32 Value, TArray<bool>& OutNeeded );
}
