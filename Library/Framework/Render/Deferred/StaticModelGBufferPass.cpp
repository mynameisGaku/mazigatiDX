// SPDX-License-Identifier: MIT
#include "StaticModelGBufferPass.h"
#include "Library/Framework/Asset/Gpu/Shader.h"
#include "Library/Framework/Render/Deferred/DeferredShaders.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Mesh/StaticModelPassMesh.h"
#include "MazigatiEngineShaderSources.generated.h"

namespace
{
	// StaticModelVertex.hlsl の b5 と同じ並び。
	struct FStaticModelVertexConstants
	{
		FMatrix4x4 World; // モデルから世界への変換。
		FMatrix4x4 LocalToClip; // モデルからカメラのクリップ座標への変換。
		FMatrix4x4 NormalMatrix; // 面に垂直な方向を保つ逆転置。
		FVector4 DepthParameters; // 遠い面の距離の逆数、光軸のずれ、個体の不透明度。
	};

	// 非有限な変換を GPU へ渡す前に検出する。
	bool IsFiniteMatrix( const FMatrix4x4& Matrix )
	{
		for ( const auto& Row : Matrix.m )
		{
			for ( const float32 Value : Row )
			{
				if ( !NMath::IsFinite( Value ) )
				{
					return false;
				}
			}
		}
		return true;
	}
}

bool CStaticModelGBufferPass::InitializeVertex( FString* OutMessage )
{
	if ( Vertex )
	{
		if ( OutMessage )
		{
			*OutMessage = FString();
		}
		return true;
	}
	const FString Interface = NDeferredShaders::GetStaticModelInterfaceSource(); // 頂点と画素の間の共通入力。
	Vertex = CShader::Compile( EShaderStage::Vertex, Interface + "\n" + NEngineShaderSources::Deferred_StaticModelVertex, "main", OutMessage );
	return Vertex.IsValid();
}

bool CStaticModelGBufferPass::Initialize( FString* OutMessage )
{
	if ( !InitializeVertex( OutMessage ) )
	{
		return false;
	}
	if ( Solid )
	{
		return true;
	}
	const FString Interface = NDeferredShaders::GetStaticModelInterfaceSource(); // 面情報の画素シェーダーと共有する入力。
	const FString PixelSource = FString( NDeferredShaders::GetGBufferWriteSource() ) + "\n" + Interface + "\n" + NEngineShaderSources::Deferred_StaticModelGBuffer; // 画像の有無によらず同じ配置に書く。
	auto NewSolid = CShader::Compile( EShaderStage::Pixel, FString( "#define STATIC_MODEL_TEXTURED 0\n" ) + PixelSource, "main", OutMessage );
	if ( !NewSolid )
	{
		return false;
	}
	auto NewTextured = CShader::Compile( EShaderStage::Pixel, FString( "#define STATIC_MODEL_TEXTURED 1\n" ) + PixelSource, "main", OutMessage );
	if ( !NewTextured )
	{
		return false;
	}
	auto NewMasked = CShader::Compile( EShaderStage::Pixel, FString( "#define STATIC_MODEL_TEXTURED 1\n#define STATIC_MODEL_MASKED 1\n" ) + PixelSource, "main", OutMessage );
	if ( !NewMasked )
	{
		return false;
	}
	Solid = MoveTemp( NewSolid );
	Textured = MoveTemp( NewTextured );
	Masked = MoveTemp( NewMasked );
	return true;
}

bool CStaticModelGBufferPass::Record( FDrawContext& Draw, const FStaticModelPassMesh& Mesh, const FMatrix4x4& World, const FCamera& Camera, const FCameraViewport& Viewport, FShaderHandle SolidPixel, FShaderHandle TexturedPixel, int32 TextureStage, float32 Opacity, FShaderHandle MaskedPixel ) const
{
	return RecordGeometry( Draw, Mesh, World, Camera, Viewport, INDEX_NONE, INDEX_NONE, SolidPixel, TexturedPixel, TextureStage, Opacity, MaskedPixel );
}

bool CStaticModelGBufferPass::RecordSection( FDrawContext& Draw, const FStaticModelPassMesh& Mesh, const FMatrix4x4& World, const FCamera& Camera, const FCameraViewport& Viewport, int32 Level, int32 SectionIndex, FShaderHandle SolidPixel, FShaderHandle TexturedPixel, int32 TextureStage, float32 Opacity, FShaderHandle MaskedPixel ) const
{
	if ( SectionIndex < 0 || SectionIndex >= Mesh.GetNumSections( Level ) )
	{
		return false;
	}
	return RecordGeometry( Draw, Mesh, World, Camera, Viewport, Level, SectionIndex, SolidPixel, TexturedPixel, TextureStage, Opacity, MaskedPixel );
}

bool CStaticModelGBufferPass::RecordGeometry( FDrawContext& Draw, const FStaticModelPassMesh& Mesh, const FMatrix4x4& World, const FCamera& Camera, const FCameraViewport& Viewport, int32 Level, int32 SectionIndex, FShaderHandle SolidPixel, FShaderHandle TexturedPixel, int32 TextureStage, float32 Opacity, FShaderHandle MaskedPixel ) const
{
	if ( !Vertex || !Mesh.IsValid() || !Camera.IsValid() || !Viewport.IsValid() || Camera.Projection != ECameraProjection::Perspective || !NMath::IsFinite( Opacity ) || Opacity < 0.0f || Opacity > 1.0f )
	{
		return false;
	}
	if ( !IsFiniteMatrix( World ) )
	{
		return false;
	}
	if ( Level == INDEX_NONE )
	{
		Level = Mesh.SelectLevel( World, Camera );
	}
	if ( !SolidPixel.IsValid() && !TexturedPixel.IsValid() && !MaskedPixel.IsValid() )
	{
		if ( TextureStage != 0 || Opacity != 1.0f || Mesh.IsSectionTranslucent( Level, SectionIndex ) || !Solid || !Textured || !Masked )
		{
			return false;
		}
		SolidPixel = Solid->GetShaderHandle();
		TexturedPixel = Textured->GetShaderHandle();
		MaskedPixel = Masked->GetShaderHandle();
	}
	FStaticModelVertexConstants Constants; // この配置と描画先だけに依存する定数。
	FMatrix4x4 Inverse; // 平面へ縮めたときは、通常のForwardと同じく元の行列で法線を変換する。
	Constants.World = World;
	Constants.LocalToClip = World * Camera.GetViewMatrix() * Camera.GetProjectionMatrix( Viewport );
	Constants.NormalMatrix = World.TryInverse( Inverse ) ? Inverse.Transposed() : World;
	Constants.DepthParameters = FVector4( 1.0f / Camera.Far, 2.0f * Camera.ScreenOffset.x / Viewport.Width, -2.0f * Camera.ScreenOffset.y / Viewport.Height, Opacity );
	if ( !IsFiniteMatrix( Constants.LocalToClip ) || !IsFiniteMatrix( Constants.NormalMatrix ) || !NMath::IsFinite( Constants.DepthParameters.x ) || !NMath::IsFinite( Constants.DepthParameters.y ) || !NMath::IsFinite( Constants.DepthParameters.z ) )
	{
		return false;
	}
	constexpr int32 SetupWords = 2 + ( sizeof( FDrawUseShaderData ) + sizeof( FDrawShaderConstantsData ) + sizeof( FStaticModelVertexConstants ) ) / sizeof( uint32 ); // 頂点シェーダーと定数の命令。
	if ( !Mesh.CanRecord( static_cast<int64>( Draw.GetNumWords() ) + SetupWords, SolidPixel, TexturedPixel, TextureStage, Level, MaskedPixel, SectionIndex ) )
	{
		return false;
	}
	Draw.UseVertexShader( Vertex );
	Draw.ShaderConstants( EShaderStage::Vertex, 5, Constants );
	Mesh.RecordChecked( Draw, SolidPixel, TexturedPixel, TextureStage, Level, MaskedPixel, SectionIndex );
	return true;
}
