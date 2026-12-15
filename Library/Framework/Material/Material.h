// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Interfaces/Render/IImage.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Types/Callable.h"
#include "Library/Framework/Asset/Gpu/Shader.h"
#include "Library/Framework/Material/MaterialParameterCollection.h"
#include "Library/Framework/Material/MaterialCompiler.h"
#include "Library/Framework/Material/MaterialEnvironmentMap.h"
#include "Library/Framework/Material/MaterialEval.h"
#include "Library/Framework/Material/MaterialHlsl.h"
#include "Library/Framework/Material/MaterialSceneDepth.h"
#include "Library/Framework/Material/MaterialShadowMap.h"
#include "Library/Framework/Material/MaterialSubstrate.h"
#include "Library/Framework/Material/Surface/MaterialSurfaceSnapshot.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Types/ShaderVertex.h"
#include "Library/Math/Color.h"
#include "Library/Math/Matrix4x4.h"

class CAssetSubsystem;

//=============================================================================
// CMaterial: 動かせるマテリアル
//   定義（FMaterialDefinition）を、コンパイルして（中間表現 → HLSL）、パラメーターの値を持ち、FDrawContext に、描く命令を記録する。
//   UI・描画・エフェクトのどれも知らない。DxLib も知らない（FDrawContext と CShader だけ）。
//
//   // 作る・値を決める
//   TSharedPtr<CMaterial> Material = CMaterial::Create( Definition );
//   Material->SetVector( "Tint", FVector4( 1.0f, 0.5f, 0.0f, 1.0f ) );
//   if ( !Material->IsValid() ) { /* Material->GetDiagnostics() に、場所つきの理由 */ }
//
//   // UI・Particle: 矩形に描く（ブレンドは、呼ぶ側で決める）
//   Material->DrawRect( Draw, X, Y, Width, Height, FColor32( 255, 255, 255, 255 ), FrameState );
//   // Particle: ワールドの四角形（粒子）を描く
//   Material->PrepareShaders();   // 先に、メインスレッドで
//   if ( Material->BeginParticles( Draw, FrameState ) ) { Material->DrawParticleQuad( Draw, Quad ); Material->EndParticles( Draw ); }
//   // PostProcess: シーンの絵（と深度）を読んで、矩形に描く
//   Material->DrawPostProcess( Draw, X, Y, Width, Height, SceneImage, DepthImage, FrameState );
//   // Surface: 球などのメッシュ（FShaderVertex3D）を、標準の頂点シェーダーで描く
//   Material->BeginSurface( Draw, SceneState );
//   Material->DrawSurfaceMesh( Draw, Vertices, NumVertices, Indices, NumIndices, World, Tint );
//   Material->EndSurface( Draw );
//   // Surface の光（FMaterialSceneState）: 平行光（向き・色）、点光源（4 つまで）、環境（空と地面の色、または環境マップ CMaterialEnvironmentMap）、
//   // 影（CMaterialShadowMap）。光を計算するマテリアル（DefaultLit・Substrate）が受ける
//
//   - インスタンス: CMaterial::CreateInstance( 親 ）は、親のコンパイル結果を共有して、パラメーターだけを上書きする（コンパイルし直さない）。上書きしていない値は、親の値に従う。
//   - コレクション（MPC）: BindParameterCollection で結ぶ（または、SetParameterCollectionResolver で、名前から探す関数を渡す。CMaterialSubsystem は、これを自動で行う）。
//   - シェーダーは、最初に描くとき（または PrepareShaders）に、実行のときにコンパイルする（メインスレッドだけ）。コンパイルが失敗したら、描かず false を返し、
//     GetDiagnostics() に、理由が足される。ピクセルシェーダーを実行できないバックエンド（FMaterialCapabilities）では、描かない。
//   - Reload( 新しい定義 ): 同じ名前・同じ型のパラメーターの値を引き継いで、作り直す（ホットリロード）。このマテリアルを使っているブラシなどは、そのまま使える。
//     シェーダーを作ってあったなら、メインスレッドで呼ばれたときに、同じ版（場面の画像を読む版も）を作り直す。
//   - 描いたあとの描画の状態（フィルター・テクスチャの端の扱い・使うシェーダー）は、シェーダーを止める以外は、元に戻さない（PostProcess は、フィルターを Bilinear、端を Clamp にする）。
//=============================================================================

// 毎フレームの状態（UI・Particle・PostProcess）。HLSL の g_Time・g_Rect・g_State
struct FMaterialFrameState
{
	float32 Time = 0.0f;
	float32 DeltaTime = 0.0f;
	float32 Hover = 0.0f;      // UI: 0〜1
	float32 Press = 0.0f;
	float32 Value = 0.0f;
	float32 Enabled = 1.0f;
	float32 NearPlane = 0.1f;  // PostProcess: シーンの深度を距離に直すため
	float32 FarPlane = 1000.0f;
};

// 粒子 1 つの状態（Particle ドメインの ParticleLife・ParticleAge・ParticleRandom・ParticleSpeed ノードが読む）
struct FMaterialParticleState
{
	float32 Life = 0.0f;     // 寿命の位置（生まれたときが 0、消えるときが 1）
	float32 Age = 0.0f;      // 生まれてからの秒
	float32 Random = 0.0f;   // 粒子ごとに決まった、0〜1 の数
	float32 Speed = 0.0f;    // 速さ（ワールドの長さ / 秒）
};

// Surface の場面の状態（カメラと光）。HLSL の cbScene
struct FMaterialSceneState
{
	FMatrix4x4 ViewProjection = FMatrix4x4::Identity;
	FVector3 LightDirection = FVector3( -0.4969f, -0.7951f, -0.3478f );   // 平行光が進む向き
	FVector3 CameraPosition = FVector3( 0.0f, 0.0f, 0.0f );
	float32 Time = 0.0f;
	float32 NearPlane = 0.1f;
	float32 FarPlane = 1000.0f;

	// ---- ここから下は、光を計算するマテリアル（DefaultLit・Substrate）の、フルの評価だけが使う（簡略版のバックエンドは、平行光の向きだけ）----
	FVector3 LightColor = FVector3( 0.85f, 0.85f, 0.85f );    // 平行光の色 x 強さ
	// 環境マップが無いときの環境: 鏡面には、上（+Y）が空の色、下が地面の色の、ぼんやりした映り込み。粗い面と拡散は、環境の明るさ
	FVector3 SkyColor = FVector3( 0.40f, 0.40f, 0.40f );
	FVector3 GroundColor = FVector3( 0.05f, 0.05f, 0.05f );
	FVector3 AmbientColor = FVector3( 0.15f, 0.15f, 0.15f );
	// 点光源（NumPointLights 個。FSubstrateLighting::MaxPointLights まで）
	int32 NumPointLights = 0;
	FSubstratePointLight PointLights[FSubstrateLighting::MaxPointLights];
	// 環境マップ（null なら、上の 3 つの色）と、その明るさの倍率
	TSharedPtr<CMaterialEnvironmentMap> EnvironmentMap;
	float32 EnvironmentIntensity = 1.0f;
	// ガラスから見た周囲の六面。静的な環境マップがない場合だけ使う。
	TSharedPtr<CRenderTarget> ReflectionAtlas;
	// 六面の撮影位置。反射面の位置とのずれを直すときに使う。
	FVector3 ReflectionOrigin = FVector3::Zero;
	// 六面の合成後、ガラスからの反射光だけを専用画像に書く。
	bool bCaptureGlassReflection = false;
	// 平行光の影（null なら、影は落ちない）。先に、影を落とす形を描いておく（CMaterialShadowMap）
	TSharedPtr<CMaterialShadowMap> ShadowMap;

	// ---- 水など、後ろにある不透明な物までの距離を読むマテリアル（OpaqueThickness ノード）が使う ----
	// カメラが向く向き（長さ 1）。正射影か。描く先の大きさ（画素）。SetCamera で、上のカメラの項目と一緒に決まる
	FVector3 CameraForward = FVector3( 0.0f, 0.0f, 1.0f );
	bool bOrthographic = false;
	int32 ViewportWidth = 1280;
	int32 ViewportHeight = 720;
	// 後ろの不透明な物の深度（null なら、水は、どこでも Far まで深いものとして描かれる）。先に、不透明な形を描いておく（CMaterialSceneDepth。同じカメラ・同じ描く先の大きさで）
	TSharedPtr<CMaterialSceneDepth> OpaqueDepth;
	// ガラス用。現在の描画先と別の単一サンプル RGBA16F 画像に、この面より奥までの色を複写して渡す。
	TSharedPtr<CRenderTarget> OpaqueColor;
	// ビューで生成済みの単一サンプル R32Float にある、前方距離 / Far。設定済みなら OpaqueDepth より優先する。
	TSharedPtr<CRenderTarget> OpaqueDepthImage;
	// 今回合成するガラスの前方距離 / Far。水の手前の境界にも使う。
	TSharedPtr<CRenderTarget> GlassDepthImage;
	// 水の奥の境界。既に合成したガラスを越えて水を二重に描かないために使う。
	TSharedPtr<CRenderTarget> PreviousGlassDepthImage;
	// 今回のガラス群で合成する水の前方距離 / Far。手前の境界を含み、奥の境界を除く。
	FVector2 WaterDepthRange = FVector2( 0.0f, 1.0f );

	// カメラ（行列・位置・手前と奥の面・向き・射影の種類）と、描く先の大きさを決める
	void SetCamera( const FCamera& Camera, const FCameraViewport& Viewport );

	// CPU で陰影を計算するための、同じ光（NMaterialSubstrate::ShadeSlab へ渡す。Shadow は 1 = 影の外。平行光の向きは、FSubstrateGeometry::ToLight に、-LightDirection を入れる）。
	// 環境マップは、この FMaterialSceneState が持つものを指すので、使い終わるまで、手放さないこと
	FSubstrateLighting MakeSubstrateLighting() const;
};

// コンパイルの結果（マテリアルとインスタンスで共有する）
struct FMaterialCompiled
{
	FMaterialDefinition Definition;
	FMaterialCapabilities Capabilities;
	FMaterialProgram Program;
	FString Hlsl;
	TArray<FMaterialDiagnostic> ShaderDiagnostics;   // シェーダーのコンパイルの失敗など（実行のときに足される）
	TSharedPtr<CShader> Pixel;
	TSharedPtr<CShader> Vertex;                      // Surface だけ
	TSharedPtr<CShader> ModelSurfacePixels[3]; // G-buffer、Forward、Forward+ の順で同じ材質版内で共有。
	bool bModelSurfaceTried[3] = {}; // 失敗した版をフレームごとに再コンパイルしない。
	TSharedPtr<CShader> ModelFadePixel; // モデル個体の不透明度を掛ける Surface 用の追加版。
	bool bModelFadeShaderTried = false; // 同じ材質版でコンパイル失敗を繰り返さない。
	TSharedPtr<CShader> MaskedShadowPixel; // この版の不透明度で深度を書くシェーダー。
	bool bMaskedShadowTried = false; // 同じ版で失敗したコンパイルの再試行を防ぐ。
	bool bShadersTried = false; // 場面の画像を読まない版の準備を試したか。
	bool bShadersOk = false; // 場面の画像を読まない版で描画できるか。
	bool bSurfaceVertexTried = false; // 各Surface版で共有する頂点シェーダーの準備を試したか。
	// 場面の画像（環境マップ・影のマップ）を読む版のピクセルシェーダー（番号は、環境マップ = 1、影 = 2 の和。0 は Pixel。初めて使うときに作る）
	TSharedPtr<CShader> LitPixels[4];
	bool bLitPixelsTried[4] = { false, false, false, false };
};

class CMaterial
{
public:
	using FParameterCollectionResolver = TCallable<TSharedPtr<CMaterialParameterCollection>( const FString& ParameterCollectionName )>;

	// 作る（コンパイルまで行う。エラーがあっても作れる。IsValid / GetDiagnostics で確かめる）
	static TSharedPtr<CMaterial> Create( const FMaterialDefinition& Definition, const FMaterialCapabilities& Capabilities = NMaterial::DefaultCapabilities() );
	// インスタンス: 親のコンパイル結果を共有する。親は、インスタンスより先に消えない（参照で持つ）
	static TSharedPtr<CMaterial> CreateInstance( const TSharedPtr<CMaterial>& Parent );

	// 定義を替えて、作り直す（ホットリロード）。同じ名前・型のパラメーターの値は、引き継ぐ。インスタンスには使えない（false）
	bool Reload( const FMaterialDefinition& Definition );

	bool IsInstance() const { return Parent.IsValid(); }
	const TSharedPtr<CMaterial>& GetParent() const { return Parent; }
	const FMaterialDefinition& GetDefinition() const { return GetCompiled().Definition; }
	const FMaterialProgram& GetProgram() const { return GetCompiled().Program; }
	// 材質定義でモデルビューの分類と場面画像の要求を設定する。Manual または背景を読む不透明材質なら変更せず false。
	bool ConfigureModelSceneSurface( struct FModelSceneSurfaceDraw& Out ) const;
	EMaterialDomain GetDomain() const { return GetCompiled().Program.Domain; }
	// 生成した HLSL（エディタ・確認用。HLSL の直指定は、宣言のあとに本文が付いたもの）。場面の画像（環境マップ・影）を読まない版
	const FString& GetHlsl() const { return GetCompiled().Hlsl; }
	// 場面の画像を読む版の HLSL（ほかのバックエンドが、自分でシェーダーを作るとき用）
	FString GetHlsl( const FMaterialHlslFeatures& Features ) const;
	// コンパイル（と、シェーダーの作成）の診断
	TArray<FMaterialDiagnostic> GetDiagnostics() const;
	// エラーなくコンパイルできたか
	bool IsValid() const { return GetCompiled().Program.bValid; }
	// コンパイルした回数（Reload のたびに増える。表示の更新に使える）
	int32 GetRevision() const { return Revision; }

	// ---- パラメーター（名前で）。型が違う・無い名前は false ----
	bool SetScalar( const FString& Name, float32 Value );
	bool SetVector( const FString& Name, const FVector4& Value );   // Float2〜Float4（使わない成分は、無視される）
	bool SetTexture( const FString& Name, const TSharedPtr<IImage>& Image );
	bool GetScalar( const FString& Name, float32& OutValue ) const;
	bool GetVector( const FString& Name, FVector4& OutValue ) const;
	// インスタンス: 上書きをやめて、親の値に戻す
	bool ResetParameter( const FString& Name );
	// インスタンス: 上書きしているか
	bool IsOverridden( const FString& Name ) const;
	// インスタンス: すべての上書きをやめる
	void ClearOverrides();
	// 既定の画像（ノードの TexturePath）を、アセットから読み込む（まだ画像の無い置き場だけ）
	void LoadTextures( CAssetSubsystem& Assets );

	// ---- CPU での評価（GPU を使わない。テスト・エディタのプレビュー用）----
	// Input（UV・時間・部品の状態などの入力）で、すべての命令を評価する。パラメーターの値は、いまの値（コレクションも含む）で、ここで入れる。無効なマテリアル・HLSL の直指定は false
	bool EvaluateCpu( const FMaterialEvalContext& Input, TArray<FVector4>& OutValues ) const;

	// ---- コレクション ----
	void BindParameterCollection( const TSharedPtr<CMaterialParameterCollection>& ParameterCollection );
	void SetParameterCollectionResolver( const FParameterCollectionResolver& Resolver ) { ParameterCollectionResolver = Resolver; }

	// ---- GPU ----
	// シェーダーを作る（描くとき、自動でも呼ばれる）。メインスレッドだけ。作れなければ false（理由は GetDiagnostics）
	bool PrepareShaders();
	// ゲームスレッドでSurfaceグラフの切り抜き影を準備する。対象外や作成失敗ではfalse。
	bool PrepareMaskedShadowShader();
	// 場面の画像（環境マップ・影のマップ）を読む版のシェーダーも、作っておく。BeginSurface は、メインスレッドなら、初めて使うときに自分で作るが、
	// ほかのスレッドで記録する描画（描画システムが、オブジェクトの Draw を並列に記録するとき）では作れないので、先に、これを呼んでおく（作っていなければ、その画像を使わずに描く）
	bool PrepareShaders( const FMaterialHlslFeatures& Features );
	// ゲームスレッドで指定されたSurface版だけを準備する。ほかの組み合わせをワーカーで使う場合は先に準備する。
	// 線形色を出すガラスは、指定されたローカル資源と生成ソースが一致すればバイトコードを使い、ほかの場合はコンパイルする。
	// Surface以外や、必要なシェーダーを用意できなければfalse。
	bool PrepareSurfaceShaderVariant( const FMaterialHlslFeatures& Features, const FString& PrecompiledPath = FString() );
	// 少なくとも一つの描画用シェーダーの組が準備済みならtrue。
	bool IsReady() const;

	// UI・Particle: 矩形に描く。ドメインが違う・シェーダーが作れないなら、何も記録せず false
	bool DrawRect( FDrawContext& Draw, float32 X, float32 Y, float32 Width, float32 Height, const FColor32& Tint, const FMaterialFrameState& State );
	// Particle: ワールドの四角形（粒子。ビルボード・向きが固定の板）を描く。使うシェーダー・定数・画像を決める → 四角形を描く（何度でも）→ 止める。
	// 四角形の色（FDrawQuad3DData::Color）は、マテリアルの出力に掛かる（VertexColor ノードでも読める）。画像の座標は U0・V0〜U1・V1。Handle は使わない。ブレンドと奥行きは、呼ぶ側で決める。
	// 先に、メインスレッドで PrepareShaders を呼んでおく（ここでは、シェーダーを作らない）。記録は、どのスレッドからでもよい（その間に、パラメーターを変えないこと。
	// 描画システムが、並列に記録するため）。ドメインが Particle でない・シェーダーの用意ができていないなら、何も記録せず false（そのときは、DrawParticleQuad・EndParticles を呼ばない）
	bool BeginParticles( FDrawContext& Draw, const FMaterialFrameState& State ) const;
	// Particle は、粒子ごとの数（ParticleLife・ParticleAge・ParticleRandom・ParticleSpeed ノードが読む）
	bool DrawParticleQuad( FDrawContext& Draw, const FDrawQuad3DData& Quad, const FMaterialParticleState& Particle = FMaterialParticleState() ) const;
	void EndParticles( FDrawContext& Draw ) const;
	// PostProcess: Scene（シーンの絵。ShaderRect で矩形に貼る）と Depth（無ければ null）を読んで、矩形に描く
	bool DrawPostProcess( FDrawContext& Draw, float32 X, float32 Y, float32 Width, float32 Height, const TSharedPtr<IImage>& Scene, const TSharedPtr<IImage>& Depth, const FMaterialFrameState& State );
	// Surface: 使うシェーダー・場面の定数・パラメーター・画像を決める → メッシュを描く（何度でも）→ 止める
	bool BeginSurface( FDrawContext& Draw, const FMaterialSceneState& Scene );
	// ゲームスレッドでSurfaceの定数と資源を固定する。準備失敗や他のドメインでは未作成の値を返す。
	// 公開後のメッシュ記録は、元の材質を変更・再読み込み・解放しても別スレッドから行える。
	FMaterialSurfaceSnapshot CreateSurfaceSnapshot( const FMaterialSceneState& Scene );
	// 固定材質の動的画像には、最後にCPUから反映した画素の版を使う。版作成の失敗時は無効値。
	FMaterialSurfaceSnapshot CreateSurfaceSnapshotWithCpuImageVersions( const FMaterialSceneState& Scene );
	bool DrawSurfaceMesh( FDrawContext& Draw, const FShaderVertex3D* Vertices, int32 NumVertices, const uint16* Indices, int32 NumIndices, const FMatrix4x4& World, const FColor32& Tint );
	// 分割済みの頂点を使い回す。一枚の板ガラスは色と深度で同じ向きを使う。定数または形状を記録できない場合は false。
	bool DrawSurfaceMesh( FDrawContext& Draw, const class FShaderMeshSnapshot& Geometry, const FMatrix4x4& World, const FColor32& Tint, bool bPlanarGlass = false );
	// 固定モデルの選択範囲を、ビューの光・色・深度で描く。不透明度は材質出力に一度だけ掛ける。
	// ゲームスレッドで呼ぶ。非対応のシェーダーや容量不足では false を返す。
	bool RecordBoundModelSurface( FDrawContext& Draw, const struct FModelSceneSurfaceInputs& Inputs, TArrayView<const class FShaderMeshSnapshot> Meshes, const FMatrix4x4& World, float32 Opacity );
	void EndSurface( FDrawContext& Draw );

	// 直近の描画が失敗した理由（成功なら空）
	const FString& GetLastError() const { return LastError; }

private:
	friend class CMaterialShadowMap;
	struct FValue
	{
		FString Name;
		FVector4 Value = FVector4( 0.0f, 0.0f, 0.0f, 0.0f );
	};

	struct FTextureValue
	{
		FString Name;
		TSharedPtr<IImage> Image;
	};

	CMaterial() = default;

	const FMaterialCompiled& GetCompiled() const { return Parent ? Parent->GetCompiled() : *Compiled; }
	FMaterialCompiled& GetCompiled() { return Parent ? Parent->GetCompiled() : *Compiled; }
	void Compile( const FMaterialDefinition& Definition, const FMaterialCapabilities& Capabilities );
	// 名前のパラメーターの、いまの値（インスタンスは、上書き → 親）。無ければ false
	bool FindEffectiveValue( const FMaterialParamSlot& Slot, FVector4& OutValue ) const;
	TSharedPtr<IImage> FindEffectiveTexture( const FString& Name ) const;
	TSharedPtr<CMaterialParameterCollection> FindParameterCollection( const FString& ParameterCollectionName ) const;
	// g_Params の中身（パラメーターごとに 4 つ組 1 つ。コレクションの値は、いま読む）
	void BuildParamBlock( TArray<FVector4>& OutBlock ) const;
	// 各画像を描画へ渡す。捕捉時は動的画像の版を保持し、作成できなければfalse。
	bool BindTextures( FDrawContext& Draw, const TSharedPtr<IImage>& Scene, const TSharedPtr<IImage>& Depth, FMaterialSurfaceSnapshotData* Capture = nullptr, bool bCaptureCpuImages = false ) const;
	// 既存のSurface記録を使い、指定された場合は画像の版も捕捉する。
	bool RecordSurface( FDrawContext& Draw, const FMaterialSceneState& Scene, FMaterialSurfaceSnapshotData* Capture, bool bCaptureCpuImages, const TSharedPtr<CShader>& PixelOverride = {} );
	// 画像の参照を固定する経路と、CPU画素の版を取得する経路の共通処理。
	FMaterialSurfaceSnapshot CaptureSurface( const FMaterialSceneState& Scene, bool bCaptureCpuImages );
	// 各Surface版の頂点シェーダーを共有し、未作成ならゲームスレッドで準備する。失敗ならfalse。
	bool PrepareSurfaceVertexShader();
	// 場面の画像を読む版のピクセルシェーダー（初めてなら作る。作れなければ null）
	TSharedPtr<CShader> FindLitPixel( const FMaterialHlslFeatures& Features, const FString& PrecompiledPath = FString() );
	void UnbindTextures( FDrawContext& Draw ) const;
	bool Fail( const FString& Message );
	FValue* FindValue( TArray<FValue>& Values, const FString& Name );
	const FValue* FindValue( const TArray<FValue>& Values, const FString& Name ) const;

	TSharedPtr<FMaterialCompiled> Compiled;    // 親がいなければ、ここ
	TSharedPtr<CMaterial> Parent;
	TArray<FValue> Values;                     // 上書き（インスタンス）/ 現在の値（親なし）
	TArray<FTextureValue> Textures;
	TArray<TSharedPtr<CMaterialParameterCollection>> ParameterCollections;
	FParameterCollectionResolver ParameterCollectionResolver;
	FString LastError;
	int32 Revision = 1;
};
