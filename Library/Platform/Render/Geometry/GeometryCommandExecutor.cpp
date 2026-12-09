// SPDX-License-Identifier: MIT
#include "GeometryCommandExecutor.h"

CGeometryCommandExecutor::CGeometryCommandExecutor( IRenderGeometry3D* InGeometry, ITextureDrawSource* InTextures, IGeometryBufferSource* InBuffers, IStaticModelSource* InModels )
	: Run( InGeometry, InTextures, InBuffers, InModels )
	, Forward( Run )
	, Submitter( Run, Forward )
	, Batch( Run, Submitter )
	, StateCommands( Run )
	, ShapeCommands( Run, Submitter, Batch )
	, ModelCommands( Run, Submitter, Forward )
{
}

void CGeometryCommandExecutor::SetShaderSource( IShaderDrawSource* InSource )
{
	Batch.Flush();
	Run.ShaderSource = InSource;
}

void CGeometryCommandExecutor::BeginShadowCasting( const FMatrix4x4& InLightViewProjection )
{
	Batch.Flush();
	Run.bShadowCasting = true;
	Run.LightViewProjection = InLightViewProjection;
}

void CGeometryCommandExecutor::EndShadowCasting()
{
	Batch.Flush();
	Run.bShadowCasting = false;
}

void CGeometryCommandExecutor::SetGeometry( IRenderGeometry3D* InGeometry )
{
	Batch.Flush();
	Run.Geometry = InGeometry;
}

void CGeometryCommandExecutor::SetBlend( EGeometryBlend Blend )
{
	Batch.Flush();
	Run.State.Blend = Blend;
}

void CGeometryCommandExecutor::SetCustomBlend( const FGeometryCustomBlend& Blend )
{
	Batch.Flush();
	Run.State.CustomBlend = Blend;
}

void CGeometryCommandExecutor::SetForwardPath( bool bEnable )
{
	Batch.Flush();
	Run.bUseForwardPath = bEnable;
}

void CGeometryCommandExecutor::SetShadowReceiver( int32 Slot, int32 ShadowMap )
{
	if ( Slot < 0 || Slot >= 3 )
	{
		return;
	}
	Batch.Flush();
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
	Batch.Flush(); // まとめた立体図形を、モデルより先に描く（描く順序を保つ）。
	return ModelCommands.DrawModel( Data, Alpha, bAlphaBlend );
}

CGeometryCommandExecutor::EResult CGeometryCommandExecutor::DrawModelView( const FStaticModelDrawView& Model, int32 Alpha, bool bAlphaBlend )
{
	Batch.Flush();
	return ModelCommands.DrawModelView( Model, Alpha, bAlphaBlend );
}

CGeometryCommandExecutor::EResult CGeometryCommandExecutor::DrawModelViewAt( const FStaticModelDrawView& Model, const float32 ( &Matrix )[12], int32 Alpha, bool bAlphaBlend )
{
	Batch.Flush();
	return ModelCommands.DrawModelViewAt( Model, Matrix, Alpha, bAlphaBlend );
}

CGeometryCommandExecutor::EResult CGeometryCommandExecutor::DrawValidatedModelSectionAt( const FStaticModelDrawView& Model, int32 SectionIndex, const float32 ( &Matrix )[12], int32 Alpha, bool bAlphaBlend )
{
	Batch.Flush();
	return ModelCommands.DrawValidatedModelSectionAt( Model, SectionIndex, Matrix, Alpha, bAlphaBlend );
}

bool CGeometryCommandExecutor::CanBatchShape( const FDrawCommandView& View ) const
{
	return CGeometryShapeBatch::CanBatch( View );
}

void CGeometryCommandExecutor::FlushShapeBatch()
{
	Batch.Flush();
}

CGeometryCommandExecutor::EResult CGeometryCommandExecutor::Execute( const FDrawCommandView& View, FDrawRgb Bright, int32 Alpha, bool bAlphaBlend )
{
	if ( !CGeometryShapeBatch::CanBatch( View ) )
	{
		Batch.Flush(); // まとめた図形を、状態を替える命令やほかの描画の前に、描く（描く順序を保つ。まとめていなければ、何もしない）。
	}
	EResult Result = StateCommands.Execute( View ); // カメラ・ワールド・深度・ライト・フォグなどの状態。
	if ( Result == EResult::NotHandled )
	{
		Result = ShapeCommands.Execute( View, Bright, Alpha, bAlphaBlend ); // 3Dの図形。
	}
	if ( Result == EResult::NotHandled )
	{
		Result = ModelCommands.Execute( View, Alpha, bAlphaBlend ); // 静的モデル・メッシュ。
	}
	return Result;
}
