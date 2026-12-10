// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Asset/AssetBackend.h"
#include "Library/Core/Interfaces/Render/IRenderTextureResources.h"
#include "Library/Platform/Render/Texture/TextureAssetStore.h"
#include "Library/Framework/Subsystem/AppSubsystem.h"
#include "Library/Core/Interfaces/Render/ITextureDrawSource.h"
#include "Library/Platform/Render/Geometry/GeometryBufferStore.h"
#include "Library/Framework/Render/Mesh/ModelMaterialGeometry.h"
#include "Library/Platform/Render/Model/StaticModelStore.h"
#include "Library/Platform/Windows/Text/WindowsFontStore.h"
#include "Library/Platform/DX12/Pipeline/Forward/DX12ForwardMeshRenderer.h"
#include "Library/Platform/DX12/Pipeline/Shader/DX12ShaderService.h"


// 画像と静的モデルを登録する。音声・GPUの独自シェーダーは未対応として返す。
class CDX12AssetBackendSubsystem : public CAppSubsystem, public IAssetBackend, public ITextureDrawSource, public IGeometryBufferSource, public IStaticModelSource, public IFontDrawSource, public IRenderTargetDrawSource, public IShaderDrawSource
{
public:
	// DX12が選ばれた場合だけ作る。
	bool ShouldCreateSubsystem( CEngine& Engine ) const override;
	// GPUと文脈を先に作る。
	void Initialize( FSubsystemCollection& Collection ) override;
	// GPU資源の所有者へ解放を戻す。プラットフォームより先に呼ばれる。
	void Deinitialize() override;
	// 画像を同期読み込みする。bAsyncでもその場で完了する。
	int32 LoadTexture( const FString& Path, bool bAsync ) override;
	// 線形データ画像を読み込み、用途に合ったミップで登録する。
	int32 LoadTextureData( const FString& Path, bool bAsync ) override;
	// WICが対応するファイル内容を展開して登録する。失敗時は-1。
	int32 CreateTextureFromMemory( const void* FileImage, usize Size ) override;
	// 元の画像の矩形を共有する派生画像を登録する（SplitTexture など）。GPU資源は元の画像と同じ。
	int32 CreateTextureRegion( int32 Source, int32 X, int32 Y, int32 Width, int32 Height ) override;
	// 派生画像の、元の画像の中の矩形（半 texel 内側のUV）。3Dの面へ渡す。
	bool GetTextureUvBounds( int32 Texture, float32 ( &OutUV )[4] ) override;
	// 有効な登録画像だけ大きさを返す。
	bool GetTextureSize( int32 Texture, int32& OutWidth, int32& OutHeight ) override;
	// このフレームの描画が終わるまで実画像の解放を延期する。
	void DeleteTexture( int32 Texture ) override;
	// RGBA8の画素をコピーしてGPUへ送る。不正入力では-1。
	int32 CreateTextureFromPixels( int32 Width, int32 Height, const FColor32* Pixels ) override;
	// 同じ寸法の登録画像を更新する。不正入力では変更しない。
	bool UpdateTexturePixels( int32 Texture, int32 Width, int32 Height, const FColor32* Pixels ) override;
	// メモリの画像をWICでRGBA8へ展開する。失敗時は出力を保つ。
	bool DecodeImage( const void* FileImage, usize Size, int32& OutWidth, int32& OutHeight, TArray<FColor32>& OutPixels ) override;
	// ファイルを展開する。失敗時は出力を保つ。
	bool DecodeImageFile( const FString& Path, int32& OutWidth, int32& OutHeight, TArray<FColor32>& OutPixels ) override;
	// RGBA8をPNG・BMP・JPEGへ保存する。PNG圧縮率の個別指定は未対応としてfalse。
	bool SavePixels( int32 Width, int32 Height, const FColor32* Pixels, const FString& Path, const FImageSaveOptions& Options ) override;
	// 有効な画像だけ描画側へ貸す。
	bool GetTextureDrawView( int32 Handle, FTextureDrawView& Out ) override;
	// 登録番号の GPU 資源の番号（計算シェーダーへ渡す）。
	bool GetTextureResource( int32 Handle, FTextureResourceHandle& Out ) override;
	// 計算シェーダーが書けるRGBA8の画像を作る。
	int32 CreateComputeTexture( int32 Width, int32 Height ) override;
	// 描き込める画像（描画先）を作る。8ビットのRGBAだけ（浮動小数点の形式は-1）。マルチサンプルの指定は使わない（なしで作る）。
	int32 CreateRenderTarget( const FRenderTargetDesc& Desc ) override;
	// 描画先の矩形の画素を読む。フレームの外・描画先でない番号はfalse。
	bool ReadRenderTargetPixels( int32 Target, int32 X, int32 Y, int32 Width, int32 Height, TArray<FColor32>& OutPixels ) override;
	// 描画先の矩形を、ファイルに保存する。
	bool SaveRenderTarget( int32 Target, int32 X, int32 Y, int32 Width, int32 Height, const FString& Path, const FImageSaveOptions& Options ) override;
	// 描画先として作った画像だけ、色と深度の資源を描画側へ貸す。
	bool GetRenderTargetDrawView( int32 Handle, FRenderTargetDrawView& Out ) override;
	// 画像の処理の一時の描画先（元と先が同じ画像のときに使う）。
	bool AcquireScratchTarget( int32 Width, int32 Height, int32& OutHandle ) override;
	// 編集メッシュを共通の形状保管へ変換する。失敗時は両出力を保つ。
	bool CreateMeshBuffers( const FMeshVertex* Vertices, int32 NumVertices, const uint32* Indices, int32 NumIndices, int32& OutVertexBuffer, int32& OutIndexBuffer ) override;
	// ゼロ頂点を登録する。不正な数・保持上限超過は-1。
	int32 MakeVertexBuffer( int32 NumVertices ) override;
	// 検査済みの頂点だけを書き込む。失敗時は内容を保つ。
	bool WriteVertexBuffer( int32 VertexBuffer, int32 StartIndex, const FDrawVertex3D* Vertices, int32 NumVertices ) override;
	// 頂点の登録を解放する。
	void DeleteVertexBuffer( int32 VertexBuffer ) override;
	// ゼロindexと入力形式を登録する。
	int32 MakeIndexBuffer( int32 NumIndices, bool b32Bit ) override;
	// 16／32bitのindexを展開して更新する。失敗時は内容を保つ。
	bool WriteIndexBuffer( int32 IndexBuffer, int32 StartIndex, const void* Indices, int32 NumIndices ) override;
	// indexの登録を解放する。
	void DeleteIndexBuffer( int32 IndexBuffer ) override;
	// 同期の命令解釈にだけ頂点を貸す。
	bool GetVertexBufferView( int32 Handle, FGeometryVertexBufferView& Out ) override;
	// 同期の命令解釈にだけindexを貸す。
	bool GetIndexBufferView( int32 Handle, FGeometryIndexBufferView& Out ) override;
	// 編集メッシュのキャッシュ識別を共通の形状所有者から取得する。
	bool GetMeshCacheIdentity( int32 VertexBuffer, int32 IndexBuffer, uint64& Key, uint64& Version ) override;
	// 同じ版を何度も描いたあとだけ、共有のメッシュの識別を返す（共通の形状所有者の判定を使う）。
	bool GetStableMeshCacheIdentity( int32 VertexBuffer, int32 IndexBuffer, uint64& Key, uint64& Version ) override;
	// 有効な画像・モデルの登録数を返す。GPU容量は不明。
	FBackendMemoryInfo GetMemoryInfo() override;
	// 共有している静的形状のメモリを推定する。
	int64 EstimateModelBytes( int32 Model ) override;
	// EstimateSoundBytesの未対応時の既定値。出力引数と外部状態は変更しない。
	int64 EstimateSoundBytes( int32 Sound, ESoundLoadMode Mode ) override;
	// IsLoadingの未対応時の既定値。出力引数と外部状態は変更しない。
	bool IsLoading( int32 Handle ) override;
	// GetNumLoadingの未対応時の既定値。出力引数と外部状態は変更しない。
	int32 GetNumLoading() override;
	// FBX／OBJを同期で取り込む。非静的・不正な入力は負を返す。
	int32 LoadModel( const FString& Path, bool bAsync ) override;
	// FBXとOBJは元形式を直接取り込む。アニメーション等の対応は読み込み時に検査する。
	bool CanLoadModelSource( const FString& Path ) const override;
	// 描画中だけ不変形状を借りる。
	bool GetStaticModelDrawView( int32 Handle, FStaticModelDrawView& Out ) override;
	bool GetStaticModelSkinnedDrawView( int32 Handle, FStaticModelDrawView& Out ) override;
	// 描く命令からの、モデルの状態の設定（アニメーションの時間・割合・配置）と、骨の一時的な上書きに使う、モデルの窓口。
	IModelBackend* GetStaticModelBackend() override;
	bool SetStaticModelPlacement( int32 Handle, const float32 ( &Matrix )[12] ) override;
	bool SetStaticModelAnimTime( int32 Handle, int32 AttachIndex, float32 Time ) override;
	bool SetStaticModelAnimRate( int32 Handle, int32 AttachIndex, float32 Rate ) override;
	bool SetStaticModelAnimFrameRate( int32 Handle, int32 AttachIndex, int32 Frame, float32 Rate, bool bIncludeChildren ) override;
	// 借用画像を含む静的面データをコピーする。
	bool GetStaticModelSurface( int32 Model, FStaticModelSurfaceData& Out ) override;
	// モデル座標の外接箱。失敗時は両出力を保つ。
	bool GetModelBounds( int32 Model, float32 ( &OutMin )[3], float32 ( &OutMax )[3] ) override;
	// フレーム変換済みの静的三角形をコピーする。
	bool GetModelCollisionMesh( int32 Model, TArray<float32>& OutPositions, TArray<uint32>& OutIndices ) override;
	// 静的なフレーム・メッシュ・材質・画像の構造をコピーする。
	bool GetModelStructure( int32 Model, FModelStructure& Out ) override;
	bool GetModelMeshData( int32 Model, int32 Mesh, bool bCurrentPose, FModelMeshData& Out ) override;
	// 現在は読み込んだ材質色だけを答える。
	bool GetModelMaterialColors( int32 Model, int32 Material, FModelMaterialColors& Out ) override;
	bool SetModelMaterialColors( int32 Model, int32 Material, const FModelMaterialColors& Colors ) override;
	bool PrepareModelCollision( int32 Model ) override;
	bool RaycastModel( int32 Model, const FVector3& From, const FVector3& To, FModelHit& Out ) override;
	bool OverlapModelSphere( int32 Model, const FVector3& Center, float32 Radius, TArray<FModelHit>& Out ) override;
	// 個体別の不透明度を取得する。
	bool GetModelOpacity( int32 Model, float32& Out ) override;
	// 個体別の不透明度を設定する。0〜1の有限値のみ。
	bool SetModelOpacity( int32 Model, float32 Opacity ) override;
	// 静的フレームの親基準行列だけを取得する。Worldは未対応。
	bool GetModelFrameMatrix( int32 Model, int32 Frame, EModelFrameSpace Space, FMatrix4x4& Out ) override;
	// 不変形状と画像を共有する別の個体を作る。
	int32 DuplicateModel( int32 Source ) override;
	// 固定モデルで使用する手作りの下位形状を、個体の複製へ引き継げる形で登録する。
	bool SetStaticModelLods( int32 Model, TArrayView<const FStaticModelLodBinding> Levels ) override;
	// 個体を解放する。最後の共有個体が画像も解放する。
	void DeleteModel( int32 Model ) override;
	// GetModelAnimCountの未対応時の既定値。出力引数と外部状態は変更しない。
	int32 GetModelAnimCount( int32 Model ) override;
	// GetModelAnimNameの未対応時の既定値。出力引数と外部状態は変更しない。
	FString GetModelAnimName( int32 Model, int32 AnimIndex ) override;
	// GetModelAnimLengthの未対応時の既定値。出力引数と外部状態は変更しない。
	float32 GetModelAnimLength( int32 Model, int32 AnimIndex ) override;
	// AttachModelAnimの未対応時の既定値。出力引数と外部状態は変更しない。
	int32 AttachModelAnim( int32 Model, int32 AnimIndex, int32 SourceModel ) override;
	float32 GetModelAnimUnitsPerSecond( int32 Model, int32 AnimIndex ) override;
	bool SampleModelAnimFrameLocalMatrix( int32 Model, int32 AttachIndex, int32 Frame, float32 Time, FMatrix4x4& Out ) override;
	bool GetModelFramePosition( int32 Model, int32 FrameIndex, float32 ( &OutPosition )[3] ) override;
	bool GetModelFrameLocalMatrixOverride( int32 Model, int32 Frame, bool& bOutOverridden, FMatrix4x4& Out ) override;
	bool SetModelFrameLocalMatrixOverride( int32 Model, int32 Frame, const FMatrix4x4& LocalToParent ) override;
	bool ClearModelFrameLocalMatrixOverride( int32 Model, int32 Frame ) override;
	bool GetModelFrameVisible( int32 Model, int32 Frame, bool& bOut ) override;
	bool SetModelFrameVisible( int32 Model, int32 Frame, bool bVisible ) override;
	bool GetModelMeshVisible( int32 Model, int32 Mesh, bool& bOut ) override;
	bool SetModelMeshVisible( int32 Model, int32 Mesh, bool bVisible ) override;
	bool GetModelShapeRate( int32 Model, int32 Shape, float32& Out ) override;
	bool SetModelShapeRate( int32 Model, int32 Shape, float32 Rate ) override;
	// モデル材質効果が選んだ材質の面（バックエンドに依らない共通の形状を、番号で持つ）。
	int32 CreateModelMaterialGeometry( const FStaticModelSurfaceData& Surface, int32 MaterialIndex ) override;
	void DeleteModelMaterialGeometry( int32 Geometry ) override;
	TSharedPtr<const FModelMaterialGeometry> FindStaticModelMaterialGeometry( int32 Geometry ) override;
	bool GetStaticModelMeshDrawn( int32 Handle, int32 SourceMesh, int32 SourceFrame, bool& bOut ) override;
	// DetachModelAnimの未対応時の既定値。出力引数と外部状態は変更しない。
	void DetachModelAnim( int32 Model, int32 AttachIndex ) override;
	// 静的モデルの元メッシュ数を返す。
	int32 GetModelMeshCount( int32 Model ) override;
	// 静的モデルのフレーム数を返す。
	int32 GetModelFrameCount( int32 Model ) override;
	// 有効な静的フレームの名前を返す。
	FString GetModelFrameName( int32 Model, int32 FrameIndex ) override;
	// SaveModelToMV1の未対応時の既定値。出力引数と外部状態は変更しない。
	bool SaveModelToMV1( int32 Model, const FString& Path, const FModelSaveOptions& Options, FString& OutWarning ) override;
	// シェーダーを登録する・コンパイルする・手放す（DX12はShader Model 5だけ）。描くときは、DrawShaderが、パイプラインを作って使う。
	int32 MakeShader( EShaderStage Stage, const void* Code, int32 NumBytes ) override;
	int32 MakeShaderWithSceneLinearVariant( EShaderStage Stage, const void* Code, int32 NumBytes, const void* SceneLinearCode, int32 SceneLinearBytes ) override;
	void DeleteShader( int32 Shader ) override;
	bool CompileShader( EShaderStage Stage, const char* Source, int32 NumBytes, const char* SourceName, const char* EntryPoint, const char* ShaderModel, TArray<uint8>& OutCode, FString& OutMessage ) override;
	bool IsShaderValid( int32 Shader, EShaderStage Stage ) const override;
	bool DrawShader( const FShaderDrawRequest& Request, IRenderGeometry3D& Geometry ) override;
	// 共有のメッシュを GPU に置いて、変換と光を GPU で計算して描く（Forward。R2）。
	bool DrawForwardMesh( const FForwardMeshDraw& Draw, IRenderGeometry3D& Geometry ) override;
	// この実行先は共有メッシュのインスタンス描画を記録できる。
	bool SupportsForwardMeshInstancing() const override { return true; }
	// 固定した同じ範囲の個体をまとめて記録する。記録できなければ false。
	bool DrawForwardMeshInstances( const FForwardMeshDraw& Draw, TArrayView<const FForwardMeshInstance> Instances, IRenderGeometry3D& Geometry ) override;
	void SetShadowPass( int32 ShadowMap, const FMatrix4x4& LightViewProjection, float32 AdjustDepth, int32 Width, int32 Height ) override;
	bool GetShadowPass( int32 ShadowMap, FMatrix4x4& OutLightViewProjection, float32& OutAdjustDepth, int32& OutWidth, int32& OutHeight ) const override;
	// シャドウマップ（影の絵）。光から見た深度を書く、R32Floatの描画先（と深度）として作る。
	int32 MakeShadowMap( int32 Width, int32 Height ) override;
	void DeleteShadowMap( int32 ShadowMap ) override;
	bool GetShadowMapViewProjection( int32 ShadowMap, float32 ( &OutMatrix )[16] ) override;
	// フォントを登録する（OSの文字で描く。番号と指定は、共通のフォントの表が持つ）。使えない指定は-1。
	int32 MakeFont( const FFontDesc& Desc ) override;
	// フォントの番号を空ける。
	void DeleteFont( int32 Font ) override;
	// 文字列の幅を測る。無効な番号は0。
	int32 MeasureText( int32 Font, const char* Text ) override;
	// フォントの寸法・文字列の大きさ・文字ごとの位置。無効な番号はfalse。
	bool GetFontMetrics( int32 Font, FFontMetrics& OutMetrics ) override;
	bool MeasureTextSize( int32 Font, const char* Text, FTextSize& OutSize ) override;
	bool GetTextGlyphs( int32 Font, const char* Text, TArray<FTextGlyph>& OutGlyphs ) override;
	// 環境にあるフォントを調べる。
	bool IsFontAvailable( const FString& Face ) override;
	void GetFontNames( TArray<FString>& OutNames ) override;
	// フォントファイルを、このアプリの間だけ使えるようにする／やめる。
	bool AddFontFile( const FString& Path ) override;
	void RemoveFontFile( const FString& Path ) override;
	// 描画の命令を解釈する側へ、フォントの値と大きさを渡す。
	bool GetFontDrawView( int32 Font, FRenderTextFont& Out ) override;
	// 文字の代わりに画像を入れる／やめる（DxLibのAddFontImageToHandle）。
	bool AddFontCharImage( int32 Font, const char* Character, int32 Image, int32 DrawX, int32 DrawY, int32 Advance ) override;
	void RemoveFontCharImage( int32 Font, const char* Character ) override;
	bool GetFontImagePlacements( int32 Font, const char* Text, int32 Length, TArray<FFontImagePlacement>& Out ) override;
	bool MeasureFontText( int32 Font, const char* Text, int32 Length, FTextSize& Out ) override;
	// 音（ISoundBackend）は、Windowsの音の登録（CWindowsSoundStoreSubsystem）へ渡す。音の登録が無ければ、読み込みは失敗する。
	int32 LoadSound( const FString& Path, ESoundLoadMode Mode, bool bAsync ) override;
	int32 DuplicateSound( int32 Source ) override;
	void DeleteSound( int32 Sound ) override;
	float32 GetSoundLength( int32 Sound ) override;
	bool GetSoundInfo( int32 Sound, FSoundInfo& Out ) override;
	int32 CreateSoundFromPcm( const FPcmBuffer& Pcm ) override;
	bool DecodeSoundFile( const FString& Path, FPcmBuffer& Out ) override;
	TArray<FString> GetReadableSoundExtensions() const override;
private:
	class CWindowsSoundStoreSubsystem* SoundStore = nullptr; // 音の登録（借用）。
	class IGpuMemoryInfo* GpuMemory = nullptr; // GPUメモリの問い合わせ先（借用）。
	CGeometryBufferStore Buffers; // APIに依存しない登録形状。
	TSharedPtr<CTextureAssetStore> Textures = MakeShared<CTextureAssetStore>(); // この登録元を弱参照し、ワーカーの解放要求もゲームスレッドへ戻す。
	CStaticModelStore Models; // 画像の所有先より先に解放する共有モデル。
	FMutex ModelMaterialLock; // 形状の表は、ゲームのスレッドと描画の実行スレッドの両方から使う。
	TMap<int32, TSharedPtr<const FModelMaterialGeometry>> ModelMaterialGeometries; // モデル材質効果の形状（番号から）。
	int32 NextModelMaterialGeometry = 1; // 解放後も再利用しない形状の番号。
	CWindowsFontStore Fonts; // フォントの番号の表（GPUを使わない）。
	CDX12ForwardMeshRenderer ForwardMeshes; // GPU の共有メッシュ（画像の登録より後に作り、先に手放す）。
	CDX12ShaderService ShaderService; // シェーダーの登録・パイプラインの作成・描画（画像の登録より後に作り、先に手放す）。
};
