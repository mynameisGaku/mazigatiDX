#include "DeferredSources.h"

#include "Library/Core/Collection/String.h"
#include "Library/Core/File/File.h"
#include "Library/Core/Log/Log.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Render/Deferred/DeferredShaders.h"
#include "Library/Framework/Render/LightCulling/LightCullingShaders.h"

DEFINE_LOG_CATEGORY_STATIC( LogDeferredSample, Log )

namespace
{
	// Deferred サンプルが実行時に読む HLSL の仮想フォルダー。
	// G-buffer の書き出し・読み出しの部品だけが、製品の EngineContent/Shaders/Deferred にあり、NDeferredShaders が渡す。
	constexpr const char* SourceFolder = "Engine:/SampleShaders/Deferred/";

	// 素材のファイル 1 つを、文字列として読む（先頭の BOM は外す）。読めなければ、理由をログに出して false
	bool ReadSource( CAssetSubsystem& Assets, const char* Name, FString& OutText )
	{
		// エンジン素材の仮想パスを組み立て、実ファイルを探す。
		const FString VirtualPath = FString( SourceFolder ) + Name;
		const TOptional<FString> Path = Assets.ResolvePath( VirtualPath );
		// シェーダーの UTF-8 の内容を読み込む。
		TArray<uint8> Bytes;
		if ( !Path.IsSet() || !NFile::ReadAllBytes( Path.GetValue(), Bytes ) || Bytes.IsEmpty() )
		{
			LOG( LogDeferredSample, Error, "Cannot read the shader file %s", VirtualPath.GetData() );
			return false;
		}
		int32 Offset = 0;
		if ( Bytes.Num() >= 3 && Bytes[0] == 0xEF && Bytes[1] == 0xBB && Bytes[2] == 0xBF )
		{
			Offset = 3;
		}
		OutText = FString( reinterpret_cast<const char*>( Bytes.GetData() ) + Offset, Bytes.Num() - Offset );
		return true;
	}

	// 1 つコンパイルする。失敗したら、理由をログに出して、nullptr を返す
	TSharedPtr<CShader> CompileOne( EShaderStage Stage, const FString& Source, const char* Name )
	{
		FString Message;
		TSharedPtr<CShader> Compiled = CShader::Compile( Stage, Source, "main", &Message );
		if ( !Compiled.IsValid() )
		{
			LOG( LogDeferredSample, Error, "Cannot compile the shader %s: %s", Name, Message.GetData() );
		}
		return Compiled;
	}
}

bool NDeferredSources::CompileAll( FDeferredDemoState& State, CAssetSubsystem& Assets )
{
	// 共通の部品（場面の定数・光・見せ方、物の入出力）と、シェーダーごとの本体
	FString Common;
	FString Geometry;
	FString Vertex;
	FString ForwardObject;
	FString ForwardGround;
	FString GeometryObject;
	FString GeometryGround;
	FString Lighting;
	FString Composite;
	FString Transparent;
	if ( !ReadSource( Assets, "SampleCommon.hlsli", Common ) || !ReadSource( Assets, "SampleGeometry.hlsli", Geometry ) || !ReadSource( Assets, "SampleVertex.hlsl", Vertex ) ||
		!ReadSource( Assets, "SampleForwardObject.hlsl", ForwardObject ) || !ReadSource( Assets, "SampleForwardGround.hlsl", ForwardGround ) ||
		!ReadSource( Assets, "SampleGeometryObject.hlsl", GeometryObject ) || !ReadSource( Assets, "SampleGeometryGround.hlsl", GeometryGround ) ||
		!ReadSource( Assets, "SampleLighting.hlsl", Lighting ) || !ReadSource( Assets, "SampleComposite.hlsl", Composite ) || !ReadSource( Assets, "SampleTransparent.hlsl", Transparent ) )
	{
		return false;
	}

	// 必要な部品を、シェーダーごとに、この順で連ねる。光の数と、タイルごとの光の一覧の画像の段は、先頭で決める
	//   Forward のシェーダーと、ジオメトリのパス: 一覧は t0（G-buffer を読まないので）。ライティングと、Deferred の半透明: G-buffer が t0〜t3 なので、一覧は t4
	const FString Header = FString::Printf( "#define NUM_LIGHTS %d\n", FDeferredDemoState::NumLights );
	const FString Tiles = FString( NLightCullingShaders::GetTileLightListSource() );
	const FString ForwardScene = Header + "#define TILE_LIGHTS_REGISTER t0\n" + Tiles + Common + Geometry;
	const FString DeferredScene = Header + "#define TILE_LIGHTS_REGISTER t4\n" + Tiles + Common + Geometry;
	const FString Scene = ForwardScene;
	const FString Write = FString( NDeferredShaders::GetGBufferWriteSource() ) + ForwardScene;
	const FString Read = FString( NDeferredShaders::GetGBufferReadSource() );
	State.SceneVertex = CompileOne( EShaderStage::Vertex, Scene + Vertex, "scene vertex" );
	if ( State.ModelMesh.IsValid() )
	{
		FString ForwardModel; // 固定モデルを直接照らす比較用シェーダー。
		if ( !ReadSource( Assets, "SampleForwardModel.hlsl", ForwardModel ) )
		{
			return false;
		}
		const FString ModelSource = Header + "#define TILE_LIGHTS_REGISTER t0\n" + Tiles + Common + NDeferredShaders::GetStaticModelInterfaceSource() + ForwardModel; // 両材質で同じ光と座標を使う。
		State.ModelForwardPixel = CompileOne( EShaderStage::Pixel, FString( "#define STATIC_MODEL_TEXTURED 0\n" ) + ModelSource, "forward static model" );
		State.ModelForwardTexturedPixel = CompileOne( EShaderStage::Pixel, FString( "#define STATIC_MODEL_TEXTURED 1\n" ) + ModelSource, "forward textured static model" );
		State.ModelForwardMaskedPixel = CompileOne( EShaderStage::Pixel, FString( "#define STATIC_MODEL_TEXTURED 1\n#define STATIC_MODEL_MASKED 1\n" ) + ModelSource, "forward masked static model" );
		if ( !State.ModelForwardPixel.IsValid() || !State.ModelForwardTexturedPixel.IsValid() || !State.ModelForwardMaskedPixel.IsValid() )
		{
			return false;
		}
	}
	State.ForwardObjectPixel = CompileOne( EShaderStage::Pixel, Scene + ForwardObject, "forward object" );
	State.ForwardGroundPixel = CompileOne( EShaderStage::Pixel, Scene + ForwardGround, "forward ground" );
	State.GeometryObjectPixel = CompileOne( EShaderStage::Pixel, Write + GeometryObject, "geometry object" );
	State.GeometryGroundPixel = CompileOne( EShaderStage::Pixel, Write + GeometryGround, "geometry ground" );
	State.LightingPixel = CompileOne( EShaderStage::Pixel, Read + Header + "#define TILE_LIGHTS_REGISTER t4\n" + Tiles + Common + Lighting, "lighting" );
	State.CompositePixel = CompileOne( EShaderStage::Pixel, Composite, "composite" );
	State.TransparentPixel = CompileOne( EShaderStage::Pixel, Read + DeferredScene + Transparent, "transparent" );
	return State.SceneVertex.IsValid() && State.ForwardObjectPixel.IsValid() && State.ForwardGroundPixel.IsValid() && State.GeometryObjectPixel.IsValid() && State.GeometryGroundPixel.IsValid() && State.LightingPixel.IsValid() && State.CompositePixel.IsValid() && State.TransparentPixel.IsValid();
}
