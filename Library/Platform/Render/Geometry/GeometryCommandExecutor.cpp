// SPDX-License-Identifier: MIT
#include "GeometryCommandExecutor.h"

CGeometryCommandExecutor::CGeometryCommandExecutor( IRenderGeometry3D* InGeometry, ITextureDrawSource* InTextures, IGeometryBufferSource* InBuffers, IStaticModelSource* InModels )
	: Run( InGeometry, InTextures, InBuffers, InModels )
	, Occlusion( Run )
	, Forward( Run )
	, Submitter( Run, Forward )
	, Batch( Submitter, Occlusion )
	, StateCommands( Run )
	, ShapeCommands( Run, Submitter, Batch )
	, ModelCommands( Run, Submitter, Forward )
{
}

void CGeometryCommandExecutor::SetShaderSource( IShaderDrawSource* InSource )
{
	FlushForwardMeshInstances();
	FlushShapeBatch();
	Run.ShaderSource = InSource;
}

void CGeometryCommandExecutor::BeginShadowCasting( const FMatrix4x4& InLightViewProjection )
{
	FlushForwardMeshInstances();
	FlushShapeBatch();
	Run.bShadowCasting = true;
	Run.LightViewProjection = InLightViewProjection;
}

void CGeometryCommandExecutor::EndShadowCasting()
{
	FlushForwardMeshInstances();
	FlushShapeBatch();
	Run.bShadowCasting = false;
}

void CGeometryCommandExecutor::SetGeometry( IRenderGeometry3D* InGeometry )
{
	FlushForwardMeshInstances();
	FlushShapeBatch();
	Run.Geometry = InGeometry;
}

void CGeometryCommandExecutor::SetBlend( EGeometryBlend Blend )
{
	FlushForwardMeshInstances();
	FlushShapeBatch();
	Run.State.Blend = Blend;
}

void CGeometryCommandExecutor::SetCustomBlend( const FGeometryCustomBlend& Blend )
{
	FlushForwardMeshInstances();
	FlushShapeBatch();
	Run.State.CustomBlend = Blend;
}

void CGeometryCommandExecutor::SetForwardPath( bool bEnable )
{
	FlushForwardMeshInstances();
	FlushShapeBatch();
	Run.bUseForwardPath = bEnable;
}

void CGeometryCommandExecutor::SetOcclusionBuffer( CGeometryOcclusionBuffer* InBuffer )
{
	FlushForwardMeshInstances();
	FlushShapeBatch();
	Run.Occlusion = InBuffer;
	Run.bViewProjectionValid = false; // 遮蔽用の誤差を含めて、次の命令で作り直す。
}

void CGeometryCommandExecutor::SetShadowReceiver( int32 Slot, int32 ShadowMap )
{
	if ( Slot < 0 || Slot >= 3 )
	{
		return;
	}
	FlushForwardMeshInstances();
	FlushShapeBatch();
	Run.ShadowSlotMaps[Slot] = ShadowMap < 0 ? -1 : ShadowMap;
	Run.ReceiverSlot = -1;
	for ( int32 Index = 0; Index < 3 && Run.ReceiverSlot < 0; ++Index )
	{
		Run.ReceiverSlot = Run.ShadowSlotMaps[Index] >= 0 ? Index : -1;
	}
}

bool CGeometryCommandExecutor::BuildShaderQuad( const FDrawShaderQuad3DData& Data, TArray<FDrawShaderVertex3D>& Out )
{
	return ShapeCommands.BuildShaderQuad( Data, Out );
}

CGeometryCommandExecutor::EResult CGeometryCommandExecutor::DrawModel( const FDrawModelData& Data, int32 Alpha, bool bAlphaBlend )
{
	const FScopedOcclusionTracking Tracking( Occlusion ); // この描画が深度へ効く分は、遮蔽カリングが扱う。
	Batch.Flush(); // まとめた立体図形を、モデルより先に描く（描く順序を保つ）。
	Occlusion.NoteDraw();
	return ModelCommands.DrawModel( Data, Alpha, bAlphaBlend );
}

CGeometryCommandExecutor::EResult CGeometryCommandExecutor::DrawModelView( const FStaticModelDrawView& Model, int32 Alpha, bool bAlphaBlend )
{
	const FScopedOcclusionTracking Tracking( Occlusion );
	FlushForwardMeshInstances();
	Batch.Flush();
	Occlusion.NoteDraw();
	return ModelCommands.DrawModelView( Model, Alpha, bAlphaBlend );
}

CGeometryCommandExecutor::EResult CGeometryCommandExecutor::DrawModelViewAt( const FStaticModelDrawView& Model, const float32 ( &Matrix )[12], int32 Alpha, bool bAlphaBlend )
{
	const FScopedOcclusionTracking Tracking( Occlusion );
	FlushForwardMeshInstances();
	Batch.Flush();
	Occlusion.NoteDraw();
	return ModelCommands.DrawModelViewAt( Model, Matrix, Alpha, bAlphaBlend );
}

CGeometryCommandExecutor::EResult CGeometryCommandExecutor::DrawValidatedModelSectionAt( const FStaticModelDrawView& Model, int32 SectionIndex, const float32 ( &Matrix )[12], int32 Alpha, bool bAlphaBlend )
{
	const FScopedOcclusionTracking Tracking( Occlusion );
	FlushForwardMeshInstances();
	Batch.Flush();
	Occlusion.NoteDraw();
	return ModelCommands.DrawValidatedModelSectionAt( Model, SectionIndex, Matrix, Alpha, bAlphaBlend );
}

bool CGeometryCommandExecutor::CanBatchShape( const FDrawCommandView& View ) const
{
	return CGeometryShapeBatch::CanBatch( View );
}

void CGeometryCommandExecutor::FlushShapeBatch()
{
	const FScopedOcclusionTracking Tracking( Occlusion ); // ここで描画を記録し、深度のバージョンが進んだ分を引き取る。
	Batch.Flush();
}


// 無効化するときも、すでに受け付けたモデルは現在の状態で描く。
void CGeometryCommandExecutor::SetForwardMeshInstancing( bool bEnable )
{
	FlushForwardMeshInstances();
	ModelCommands.SetForwardMeshInstancing( bEnable );
}

// モデルの一時グループを、描画命令の順序を保って出す。
void CGeometryCommandExecutor::FlushForwardMeshInstances()
{
	ModelCommands.FlushForwardMeshInstances();
}

CGeometryCommandExecutor::EResult CGeometryCommandExecutor::Execute( const FDrawCommandView& View, FDrawRgb Bright, int32 Alpha, bool bAlphaBlend )
{
	const FScopedOcclusionTracking Tracking( Occlusion ); // この命令の描画が深度へ効く分は、遮蔽カリングが扱う。
	if ( View.Type != EDrawCommand::Model3D )
	{
		FlushForwardMeshInstances();
	}
	if ( !CGeometryShapeBatch::CanBatch( View ) )
	{
		Batch.Flush(); // まとめた図形を、状態を替える命令やほかの描画の前に、描く（描く順序を保つ。まとめていなければ、何もしない）。
	}
	EResult Result = StateCommands.Execute( View ); // カメラ・ワールド・深度・ライト・フォグなどの状態。
	if ( Result != EResult::NotHandled && View.Type == EDrawCommand::ClearDepth )
	{
		Occlusion.Forget(); // 深度を消した（覚えた面は、もう GPU の深度の上限ではない）。
	}
	if ( Result == EResult::NotHandled )
	{
		Occlusion.NoteDraw(); // 描く命令: いまの状態が深度を上げうるなら、覚えた面を忘れる。
		Result = ShapeCommands.Execute( View, Bright, Alpha, bAlphaBlend ); // 3Dの図形。
	}
	if ( Result == EResult::NotHandled )
	{
		Result = ModelCommands.Execute( View, Alpha, bAlphaBlend ); // 静的モデル・メッシュ。
	}
	return Result;
}
