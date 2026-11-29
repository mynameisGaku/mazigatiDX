// SPDX-License-Identifier: MIT
#include "MaterialSceneDepth.h"

#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Material/Material.h"
#include "Library/Framework/Material/MaterialHlsl.h"
#include "Library/Framework/Material/MaterialSceneConstants.h"
#include "Library/Framework/Render/Draw/ShaderMeshSplit.h"
#include "Library/Framework/Render/State/RenderState3D.h"
#include "Library/Math/MathUtils.h"

TSharedPtr<CMaterialSceneDepth> CMaterialSceneDepth::Create( CAssetSubsystem& Assets, const FString& Name, int32 Width, int32 Height )
{
	FRenderTargetDesc Desc;
	Desc.Width = Width;
	Desc.Height = Height;
	Desc.bDepth = true;
	Desc.Format = ERenderTargetFormat::Float32;
	Desc.Channels = 1;
	if ( !Desc.IsValid() )
	{
		return TSharedPtr<CMaterialSceneDepth>();
	}
	TSharedPtr<CMaterialSceneDepth> Depth( new CMaterialSceneDepth() );
	Depth->Target = Assets.CreateRenderTarget( Name, Desc );
	Depth->Vertex = CShader::Compile( EShaderStage::Vertex, NMaterialHlsl::GetSurfaceVertexSource(), "main", nullptr );
	Depth->Pixel = CShader::Compile( EShaderStage::Pixel, NMaterialHlsl::GetSurfaceSceneDepthPixelSource(), "main", nullptr );
	if ( !Depth->Target || !Depth->Vertex || !Depth->Pixel )
	{
		return TSharedPtr<CMaterialSceneDepth>();
	}
	Depth->Width = Width;
	Depth->Height = Height;
	return Depth;
}

bool CMaterialSceneDepth::Begin( FDrawContext& Draw, const FMaterialSceneState& Scene )
{
	if ( !Target || !Vertex || !Pixel || !( Scene.NearPlane > 0.0f ) || !( Scene.FarPlane > Scene.NearPlane ) || !NMath::IsFinite( Scene.NearPlane + Scene.FarPlane ) || !Draw.PushTarget( Target ) )
	{
		return false;
	}
	// 1 = いちばん遠い（何も描かれていない所は、Far として読まれる）
	Draw.Clear( FColor32( 255, 255, 255, 255 ) );
	Draw.ClearDepth();
	FDepthState DepthState;
	DepthState.bTestDepth = true;
	DepthState.bWriteDepth = true;
	Draw.Depth( DepthState );
	Draw.Blend( EDrawBlend::Opaque );
	FMaterialSceneConstants Constants;
	Constants.ViewProjection = Scene.ViewProjection;
	Constants.CameraPosition = FVector4( Scene.CameraPosition, 1.0f );
	Constants.Time = FVector4( Scene.Time, Scene.NearPlane, Scene.FarPlane, 0.0f );
	Constants.CameraForward = FVector4( Scene.CameraForward, Scene.bOrthographic ? 1.0f : 0.0f );
	Draw.ShaderConstants( EShaderStage::Vertex, 4, Constants );
	Draw.ShaderConstants( EShaderStage::Pixel, 4, Constants );
	Draw.UseVertexShader( Vertex );
	Draw.UsePixelShader( Pixel );
	return true;
}

bool CMaterialSceneDepth::DrawMesh( FDrawContext& Draw, const FShaderVertex3D* Vertices, int32 NumVertices, const uint16* Indices, int32 NumIndices, const FMatrix4x4& World )
{
	FMaterialObjectConstants Object;
	Object.World = World;
	Draw.ShaderConstants( EShaderStage::Vertex, 5, Object );
	Draw.ShaderConstants( EShaderStage::Pixel, 5, Object );
	// 1 つの命令に収まらない大きなメッシュ（地形・水面の格子）は、分けて描く
	return NShaderMeshSplit::DrawTriangles( Draw, Vertices, NumVertices, Indices, NumIndices );
}

void CMaterialSceneDepth::End( FDrawContext& Draw )
{
	Draw.StopUsingVertexShader();
	Draw.StopUsingPixelShader();
	Draw.PopTarget();
}
