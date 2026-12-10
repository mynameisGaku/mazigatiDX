// SPDX-License-Identifier: MIT
#include "GeometryModelCommands.h"
#include "Library/Core/Profiler/ProfilerScope.h"
#include "Library/Core/Memory/Memory.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Core/Render/StaticModelLodLevel.h"
#include "Library/Core/Interfaces/Asset/ModelBackend.h"
#include "Library/Framework/Render/Draw/DrawModelFrameOverrideScope.h"
#include "Library/Framework/Render/Draw/DrawModelFramePoseData.h"
#include "Library/Framework/Render/Draw/DrawRibbonMesh.h"
#include "Library/Framework/Render/Mesh/StaticModelLod.h"
#include "Library/Platform/Render/Geometry/GeometryCommandHelpers.h"
#include "Library/Platform/Render/Geometry/GeometryQuadBuilder.h"
#include "Library/Platform/Render/Geometry/GeometryShapeBuilder.h"
#include "Library/Platform/System/BackendSupport.h"
#include "Library/Platform/System/CommandLine.h"

namespace
{
	using NGeometryCommand::Finite;
	using NGeometryCommand::ToMatrix;
	constexpr int32 MaxModelSections = 4096; // 1 モデルで検査して描ける材質範囲の上限。
}

CGeometryModelCommands::CGeometryModelCommands( FGeometryExecution& InRun, CGeometryVertexSubmitter& InSubmitter, CGeometryForwardMesh& InForward )
	: Run( InRun )
	, Culling( InRun )
	, Occlusion( InRun )
	, Submitter( InSubmitter )
	, Forward( InForward )
	, Textures( Run.Textures )
	, Models( Run.Models )
	, Buffers( Run.Buffers )
	, World( Run.World )
	, State( Run.State )
{
}

EGeometryCommandResult CGeometryModelCommands::Execute( const FDrawCommandView& View, int32 Alpha, bool bAlphaBlend )
{
	switch ( View.Type )
	{
	case EDrawCommand::Model3D:
	{
		if ( !Models || !View.CanRead<FDrawModelData>() )
		{
			return EGeometryCommandResult::Rejected;
		}
		return DrawModel( View.Read<FDrawModelData>(), Alpha, bAlphaBlend ); // 個体の配置と、静的モデルの登録番号。
	}
	// 次に描くモデルの、アニメーションの状態（DxLibのMV1SetAttachAnimTime / MV1SetAttachAnimBlendRate / MV1SetAttachAnimBlendRateToFrame）。
	case EDrawCommand::ModelAnim:
	{
		if ( !View.CanRead<FDrawModelAnimData>() )
		{
			return EGeometryCommandResult::Rejected;
		}
		const auto Data = View.Read<FDrawModelAnimData>();
		if ( Models )
		{
			Models->SetStaticModelAnimTime( Data.Handle, Data.AttachIndex, Data.Time );
			Models->SetStaticModelAnimRate( Data.Handle, Data.AttachIndex, Data.Rate );
		}
		return EGeometryCommandResult::Executed;
	}
	case EDrawCommand::ModelAnimFrame:
	{
		if ( !View.CanRead<FDrawModelAnimFrameData>() )
		{
			return EGeometryCommandResult::Rejected;
		}
		const auto Data = View.Read<FDrawModelAnimFrameData>();
		if ( Models && Data.Handle >= 0 && Data.AttachIndex >= 0 && Data.Frame >= 0 && NMath::IsFinite( Data.Rate ) )
		{
			Models->SetStaticModelAnimFrameRate( Data.Handle, Data.AttachIndex, Data.Frame, NMath::Clamp( Data.Rate, 0.0f, 1.0f ), Data.bIncludeChildren != 0 );
		}
		return EGeometryCommandResult::Executed;
	}
	case EDrawCommand::ModelFramePose3D:
	{
		// 描く間だけ骨を上書きして、描いたあとに元へ戻す（DxLib 版の ExecuteModelFramePose と同じ）。
		FDrawModelFramePoseData Header;
		if ( !Models || !NDrawModelFramePose::IsValidCommand( View, Header ) )
		{
			return EGeometryCommandResult::Rejected;
		}
		FDrawModelData Draw;
		Draw.Handle = Header.Handle;
		FMemory::Memcpy( Draw.M, Header.M, sizeof( Draw.M ) );
		Draw.AnimIndex = Header.AnimIndex;
		Draw.AnimTime = Header.AnimTime;
		if ( Header.NumOverrides == 0 )
		{
			return DrawModel( Draw, Alpha, bAlphaBlend );
		}
		IModelBackend* Backend = Models->GetStaticModelBackend();
		if ( !Backend )
		{
			return EGeometryCommandResult::Rejected;
		}
		TArray<FDrawModelFrameOverrideData> Overrides;
		for ( int32 Index = 0; Index < Header.NumOverrides; ++Index )
		{
			FDrawModelFrameOverrideData Override;
			if ( !NDrawModelFramePose::ReadOverride( View, Index, Override ) )
			{
				return EGeometryCommandResult::Rejected;
			}
			Overrides.Add( Override );
		}
		FModelFrameOverrideScope Scope( *Backend, Header.Handle, Overrides.GetData(), Overrides.Num() );
		if ( !Scope.IsApplied() )
		{
			return EGeometryCommandResult::Rejected;
		}
		const EGeometryCommandResult Result = DrawModel( Draw, Alpha, bAlphaBlend );
		Scope.Restore();
		return Result;
	}
	case EDrawCommand::Mesh3D:
	{
		if ( !Buffers || !View.CanRead<FDrawMeshData>() )
		{
			return EGeometryCommandResult::Rejected;
		}
		const auto Data = View.Read<FDrawMeshData>(); // 固定したメッシュの描画範囲。
		FGeometryVertexBufferView Vertices; // ローカル頂点。
		FGeometryIndexBufferView Indices; // 三角形の参照順。
		if ( !Finite( Data.M ) || Data.NumVertices < 3 || Data.StartIndex < 0 || Data.NumIndices <= 0 || Data.NumIndices > 65536 || Data.NumIndices % 3 != 0
			|| !Buffers->GetVertexBufferView( Data.VertexBuffer, Vertices ) || !Vertices.Vertices || Data.NumVertices > Vertices.NumVertices
			|| !Buffers->GetIndexBufferView( Data.IndexBuffer, Indices ) || !Indices.Indices || static_cast<int64>( Data.StartIndex ) + Data.NumIndices > Indices.NumIndices )
		{
			return EGeometryCommandResult::Rejected;
		}
		TArray<FDrawVertex3D> Ordered; // 全indexを検査してから記録する。
		FVector3 MeshMin; // 参照される頂点の箱（視野の外の判定に使う）。
		FVector3 MeshMax;
		for ( int32 Index = 0; Index < Data.NumIndices; ++Index )
		{
			const uint32 VertexIndex = Indices.Indices[Data.StartIndex + Index]; // この面が参照する頂点。
			if ( VertexIndex >= static_cast<uint32>( Data.NumVertices ) )
			{
				return EGeometryCommandResult::Rejected;
			}
			const auto& Vertex = Vertices.Vertices[VertexIndex]; // GPUへ渡す前にも数値を検査する。
			const FVector3 Position( Vertex.Position[0], Vertex.Position[1], Vertex.Position[2] );
			MeshMin = Index == 0 ? Position : FVector3::Min( MeshMin, Position );
			MeshMax = Index == 0 ? Position : FVector3::Max( MeshMax, Position );
			if ( !Finite( Vertex.Position ) || !Finite( Vertex.Normal ) || !NMath::IsFinite( Vertex.U ) || !NMath::IsFinite( Vertex.V ) )
			{
				return EGeometryCommandResult::Rejected;
			}
		}
		const FMatrix4x4 OldWorld = World; // この1命令の後で必ず復元する。
		const EGeometryCulling OldCulling = State.Culling; // 両面指定はこのメッシュに限る。
		FDrawMatrixData Matrix; // 同じ12要素の形式。
		FMemory::Memcpy( Matrix.M, Data.M, sizeof( Data.M ) );
		World = ToMatrix( Matrix );
		if ( Culling.IsOutsideView( MeshMin, MeshMax ) ) // 検査は済んだ。視野の完全に外のメッシュは、描かずに省く。
		{
			World = OldWorld;
			++Run.NumCulledDraws;
			return EGeometryCommandResult::Executed;
		}
		if ( Occlusion.IsHidden( MeshMin, MeshMax ) ) // 先に描いた面に完全に隠れるメッシュも、描かずに省く（省いた数は、Occlusion が数える）。
		{
			World = OldWorld;
			return EGeometryCommandResult::Executed;
		}
		if ( View.Has( FDrawFlag::TwoSided ) )
		{
			State.Culling = EGeometryCulling::None;
		}
		// Mesh3Dは既存の契約に合わせBrightを重ねず、頂点色を使う。
		uint64 MeshKey = 0, MeshVersion = 0; // GPU側で共有する頂点と添字の組。
		FStaticModelDrawSection Section = { Data.StartIndex, Data.NumIndices, Data.Texture }; // 指定された範囲だけ描く。
		FStaticModelDrawView Mesh = { Vertices.Vertices, Data.NumVertices, Indices.Indices, Indices.NumIndices, &Section, 1 };
		bool bForward = false; // GPUが受け取らなければ一度だけCPUで描く。
		if ( Buffers->GetMeshCacheIdentity( Data.VertexBuffer, Data.IndexBuffer, MeshKey, MeshVersion ) )
		{
			Mesh.MeshKey = MeshKey;
			Mesh.MeshVersion = MeshVersion;
			bForward = Forward.CanDrawForward( Mesh ) && Forward.DrawMeshForward( Mesh, Alpha, bAlphaBlend, false ) == 1;
		}
		if ( !bForward )
		{
			Ordered.Reserve( Data.NumIndices );
			for ( int32 Index = 0; Index < Data.NumIndices; ++Index )
			{
				Ordered.Add( Vertices.Vertices[Indices.Indices[Data.StartIndex + Index]] );
			}
		}
		const bool bResult = bForward || Submitter.Submit( Ordered, EGeometryTopology::Triangles, FDrawRgb(), Alpha, bAlphaBlend, Data.Texture, true, false ); // 失敗時も状態を戻す。
		World = OldWorld;
		State.Culling = OldCulling;
		return bResult ? EGeometryCommandResult::Executed : EGeometryCommandResult::Rejected;
	}
	default:
		return EGeometryCommandResult::NotHandled;
	}
}

const FStaticModelDrawView& CGeometryModelCommands::GetLodView( const FStaticModelDrawView& Base, FStaticModelDrawView& Out )
{
	if ( !Base.LodLevels || !Base.bRigidSharedGeometry || Base.SkinVertices || !Culling.PrepareViewProjection() )
	{
		return Base;
	}
	constexpr FCameraViewport HeightUnits = { 1, 1 }; // 縦横とも画面高さを単位にすると、描画先の縦横比を掛け戻す際の丸めが生じない。
	if ( LodCameraSerial != Run.ViewProjectionSerial )
	{
		LodViewProjection = Run.Camera.GetViewMatrix() * Run.Camera.GetProjectionMatrix( HeightUnits ); // 影を描く場合も表示カメラのレンズを使う。
		LodCameraSerial = Run.ViewProjectionSerial;
	}
	const int32 Level = NStaticModelLod::SelectLevel( Base, World * LodViewProjection, HeightUnits ); // カリング前に基準の箱で選ぶ。
	if ( Level == 0 || !( *Base.LodLevels )[Level - 1].IsOwnedRigidView() )
	{
		return Base;
	}
	FStaticModelDrawView Selected = ( *Base.LodLevels )[Level - 1].View; // Base と Out が同じ場合も、段の所有を先に引き継ぐ。
	Selected.Opacity = Base.Opacity; // 形状と材質だけを替え、描画中の個体の不透明度を保つ。
	Out = MoveTemp( Selected );
	return Out;
}

EGeometryCommandResult CGeometryModelCommands::DrawModel( const FDrawModelData& Data, int32 Alpha, bool bAlphaBlend )
{
	FStaticModelDrawView Model; // 同期実行中だけ借りる不変形状。
	if ( !Finite( Data.M ) )
	{
		FlushForwardMeshInstances();
		return EGeometryCommandResult::Rejected;
	}
	if ( Data.AnimIndex >= 0 )
	{
		FlushForwardMeshInstances(); // 個体の姿勢を更新する前に、それ以前の描画を出す。
		Models->SetStaticModelAnimTime( Data.Handle, Data.AnimIndex, Data.AnimTime ); // DxLibと同じく、付けていなくても、そのまま描く。
	}
	Models->SetStaticModelPlacement( Data.Handle, Data.M );
	// GPU でスキニングできる個体は、頂点を作り直さず、骨の行列だけを渡して描く（描けなければ、変形済みの頂点で、CPU の経路が続きを描く）。
	const bool bSkinned = Forward.CanDrawForward() && Models->GetStaticModelSkinnedDrawView( Data.Handle, Model ) && Forward.CanDrawForward( Model );
	if ( !bSkinned && !Models->GetStaticModelDrawView( Data.Handle, Model ) )
	{
		FlushForwardMeshInstances();
		return EGeometryCommandResult::Rejected;
	}
	const FMatrix4x4 OldWorld = World; // 従来命令では個体の配置を使い、後続へ漏らさない。
	FDrawMatrixData Matrix; // 個体の配置の12要素を読む。
	FMemory::Memcpy( Matrix.M, Data.M, sizeof( Data.M ) );
	World = ToMatrix( Matrix );
	EGeometryCommandResult Result = EGeometryCommandResult::Executed; // 視野の完全に外の個体は、描かずに省く（状態の設定は済んでいる）。
	const FStaticModelDrawView& Selected = GetLodView( Model, Model ); // 下位段を選んだときだけ、取得済みのビューをその場で差し替える。
	if ( !IsCulledModel( Selected ) )
	{
		if ( bSkinned || Data.AnimIndex >= 0 || !TryQueueForwardMeshInstance( Selected, Alpha, bAlphaBlend ) )
		{
			FlushForwardMeshInstances(); // まとめられない描画が待機中の個体を追い越さないようにする。
			Result = bSkinned ? DrawSkinnedView( Selected, Data.Handle, Alpha, bAlphaBlend ) : DrawViewInWorld( Selected, Alpha, bAlphaBlend );
		}
	}
	World = OldWorld;
	return Result;
}


// 形状と範囲が同じ間は、個体行列だけを追加する。深度に依存する CPU 遮蔽との併用時は個別に記録する。
bool CGeometryModelCommands::TryQueueForwardMeshInstance( const FStaticModelDrawView& Model, int32 Alpha, bool bAlphaBlend )
{
	if ( !bForwardMeshInstancing || ( Run.Occlusion && Run.bOcclusionCulling ) || Alpha != 255 || bAlphaBlend || Model.Opacity != 1.0f || !Model.bRigidSharedGeometry || !Model.VertexOwner || Model.SkinVertices || Model.BoneMatrices || Model.NumBones != 0 || Model.NumSections <= 0 || Model.NumSections > MaxModelSections || !Model.Sections || !Forward.CanDrawRigidInstances( Model ) )
	{
		return false;
	}
	const bool bSameMesh = Model.MeshKey == SharedMesh.MeshKey && Model.MeshVersion == SharedMesh.MeshVersion
		&& Model.Vertices == SharedMesh.Vertices && Model.Indices == SharedMesh.Indices && Model.Sections == SharedMesh.Sections
		&& Model.NumVertices == SharedMesh.NumVertices && Model.NumIndices == SharedMesh.NumIndices && Model.NumSections == SharedMesh.NumSections; // 同じ所有形状の同じ材質範囲か。
	if ( PendingInstances.Num() == FForwardMeshInstance::MaxInstances || !bSameMesh )
	{
		FlushForwardMeshInstances();
	}
	if ( PendingInstances.IsEmpty() )
	{
		const int32 Texture = Model.Sections[0].Texture; // 全範囲に共通で使う画像。負の値は画像なし。
		FTextureDrawView Image; // 現在の内容と不透明の確認結果を同じ画像から読む。
		if ( Texture >= 0 && ( State.Blend != EGeometryBlend::Alpha || State.AddressU == EGeometryTextureAddress::Border || !Textures || !Textures->GetTextureDrawView( Texture, Image ) || !Image.bFullyOpaque ) )
		{
			return false; // 透明な外周を含む設定や、不透明を確認できない画像は個別に描く。
		}
		for ( int32 Index = 1; Index < Model.NumSections; ++Index )
		{
			const int32 SectionTexture = Model.Sections[Index].Texture; // 比較する材質範囲の画像。
			if ( Texture >= 0 ? SectionTexture != Texture : SectionTexture >= 0 )
			{
				return false; // GPU に渡す画像が異なる範囲を、1 回の描画にはまとめない。
			}
		}
		// 材質で個別描画に決まる場合は先に戻り、通常経路でだけ頂点と添字を検査する。
		if ( !ValidateModelView( Model ) )
		{
			return false;
		}
		for ( int32 Index = 0; Index < Model.NumVertices; ++Index )
		{
			if ( Model.Vertices[Index].Diffuse[3] != 255 )
			{
				return false;
			}
		}
		SharedMesh = Model;
		SharedDraw = FForwardMeshDraw();
		Forward.PrepareRigidInstanceDraw( Model, SharedDraw );
		PendingInstances.Reserve( FForwardMeshInstance::MaxInstances );
	}
	FForwardMeshInstance Instance; // 共有できない個体の配置と法線の変換。
	Forward.PrepareInstance( Instance );
	PendingInstances.Add( Instance );
	return true;
}

// 記録に失敗したグループを、通常の Forward と CPU の順に、個体ごとに描き直す。
void CGeometryModelCommands::FlushForwardMeshInstances()
{
	const int32 Count = PendingInstances.Num(); // 元の提出順を保持した個体数。
	if ( Count == 0 )
	{
		return;
	}
	const TArrayView<const FForwardMeshInstance> Instances( PendingInstances.GetData(), Count ); // 同期の記録が戻るまで有効。
	if ( Count > 1 && Run.ShaderSource->DrawForwardMeshInstances( SharedDraw, Instances, *Run.Geometry ) )
	{
		++NumInstancedDraws;
		NumInstancedModels += Count;
	}
	else
	{
		const FMatrix4x4 SavedWorld = World; // 描き直し後に呼び出し元の配置へ戻す。
		const bool bMergedSections = SharedMesh.NumSections > 1; // 個別の描画では元の材質範囲を使う。
		for ( const FForwardMeshInstance& Instance : Instances )
		{
			if ( !bMergedSections && Forward.DrawPreparedInstance( SharedDraw, Instance ) )
			{
				continue;
			}
			FMemory::Memcpy( World.m, Instance.World, sizeof( Instance.World ) );
			if ( DrawModelViewFrom( SharedMesh, 255, false, bMergedSections, 0, true ) != EGeometryCommandResult::Executed )
			{
				NBackendSupport::ReportUnsupported( "Draw.Model3D", "A forward mesh instance could not be drawn and was skipped" );
			}
		}
		World = SavedWorld;
	}
	PendingInstances.Reset();
	SharedMesh = FStaticModelDrawView();
}
EGeometryCommandResult CGeometryModelCommands::DrawModelViewAt( const FStaticModelDrawView& Model, const float32 ( &Matrix )[12], int32 Alpha, bool bAlphaBlend )
{
	if ( !Finite( Matrix ) ) { return EGeometryCommandResult::Rejected; }
	const FMatrix4x4 OldWorld = World; // 効果の描画後も呼び出し元の配置を保つ。
	FDrawMatrixData Data;
	FMemory::Memcpy( Data.M, Matrix, sizeof( Data.M ) );
	World = ToMatrix( Data );
	const EGeometryCommandResult Result = DrawModelView( Model, Alpha, bAlphaBlend );
	World = OldWorld;
	return Result;
}

EGeometryCommandResult CGeometryModelCommands::DrawValidatedModelSectionAt( const FStaticModelDrawView& Model, int32 SectionIndex, const float32 ( &Matrix )[12], int32 Alpha, bool bAlphaBlend )
{
	if ( !Finite( Matrix ) || SectionIndex < 0 || SectionIndex >= Model.NumSections || !Model.Sections || !Model.Indices ) { return EGeometryCommandResult::Rejected; }
	FStaticModelDrawSection Section = Model.Sections[SectionIndex]; // 添字配列の先頭を範囲に合わせる。
	if ( Section.FirstIndex < 0 || Section.NumIndices <= 0 || static_cast<int64>( Section.FirstIndex ) + Section.NumIndices > Model.NumIndices ) { return EGeometryCommandResult::Rejected; }
	FStaticModelDrawView Slice = Model;
	Slice.Indices = Model.Indices + Section.FirstIndex;
	Slice.NumIndices = Section.NumIndices;
	Section.FirstIndex = 0;
	Slice.Sections = &Section;
	Slice.NumSections = 1;
	Slice.MeshKey = 0;
	Slice.MeshVersion = 0;
	const FMatrix4x4 OldWorld = World;
	FDrawMatrixData Data;
	FMemory::Memcpy( Data.M, Matrix, sizeof( Data.M ) );
	World = ToMatrix( Data );
	const EGeometryCommandResult Result = DrawModelViewFrom( Slice, Alpha, bAlphaBlend, false, 0, true );
	World = OldWorld;
	return Result;
}

bool CGeometryModelCommands::AreSectionRangesValid( const FStaticModelDrawView& Model ) const
{
	int32 ExpectedIndex = 0; // すべての範囲を描く前に検査する。
	for ( int32 Index = 0; Index < Model.NumSections; ++Index )
	{
		const auto& Section = Model.Sections[Index]; // 連続した材質範囲。
		if ( Section.FirstIndex != ExpectedIndex || Section.NumIndices <= 0 || Section.NumIndices % 3 != 0 || static_cast<int64>( Section.FirstIndex ) + Section.NumIndices > Model.NumIndices )
		{
			return false;
		}
		ExpectedIndex += Section.NumIndices;
	}
	return ExpectedIndex == Model.NumIndices;
}

bool CGeometryModelCommands::AreSectionsValid( const FStaticModelDrawView& Model ) const
{
	if ( !AreSectionRangesValid( Model ) )
	{
		return false;
	}
	for ( int32 Index = 0; Index < Model.NumSections; ++Index )
	{
		const auto& Section = Model.Sections[Index]; // 連続した材質範囲。
		if ( Section.Texture >= 0 )
		{
			FTextureDrawView Image; // 後の材質の画像が無い場合も先に失敗する。
			if ( !Textures || !Textures->GetTextureDrawView( Section.Texture, Image ) || Image.Binding == 0 || Image.Width <= 0 || Image.Height <= 0 )
			{
				return false;
			}
		}
	}
	return true;
}

bool CGeometryModelCommands::IsCulledModel( const FStaticModelDrawView& Model ) const
{
	// 箱が無い（頂点が有限でない・骨が範囲の外・箱を持たない実行先）か、材質範囲が正しくないビューは、描く側の検査に任せる（断られ方を変えない）。
	if ( !Model.bHasBounds || !Model.Vertices || !Model.Indices || !Model.Sections || Model.NumIndices <= 0 || Model.NumSections <= 0 || !AreSectionRangesValid( Model ) )
	{
		return false;
	}
	const FVector3 Min( Model.BoundsMin[0], Model.BoundsMin[1], Model.BoundsMin[2] );
	const FVector3 Max( Model.BoundsMax[0], Model.BoundsMax[1], Model.BoundsMax[2] );
	if ( Culling.IsOutsideView( Min, Max ) )
	{
		++Run.NumCulledDraws;
		return true;
	}
	return Occlusion.IsHidden( Min, Max ); // 隠れるときは、Occlusion が数える。
}

EGeometryCommandResult CGeometryModelCommands::DrawSkinnedView( const FStaticModelDrawView& Model, int32 Handle, int32 Alpha, bool bAlphaBlend )
{
	PROFILE_SCOPE_OWNER( NProfileCategory::Platform, "Draw", "Geometry.ModelSkinned" );
	if ( Model.NumIndices == 0 && Model.NumSections == 0 )
	{
		return EGeometryCommandResult::Executed; // 描くものが無い（すべて非表示）。
	}
	// 頂点・添字・骨と重みの中身は、個体の所有先が、作るときに検査してある（有限・範囲の中）。ここでは、毎フレーム変わる骨の行列と、材質範囲だけを検査する。
	if ( !Model.Vertices || !Model.Indices || !Model.Sections || !Model.SkinVertices || !Model.BoneMatrices || Model.NumBones <= 0 || Model.NumBones > MaxStaticModelSkinBones
		|| Model.NumVertices <= 0 || Model.NumIndices <= 0 || Model.NumSections <= 0 || Model.NumSections > MaxModelSections
		|| !NMath::IsFinite( Model.Opacity ) || Model.Opacity < 0 || Model.Opacity > 1 || !AreSectionsValid( Model ) )
	{
		return EGeometryCommandResult::Rejected;
	}
	for ( int32 Index = 0; Index < Model.NumBones * 12; ++Index )
	{
		if ( !NMath::IsFinite( Model.BoneMatrices[Index] ) )
		{
			return EGeometryCommandResult::Rejected;
		}
	}
	if ( Model.Opacity == 0 )
	{
		return EGeometryCommandResult::Executed;
	}
	const int32 ModelAlpha = NMath::Clamp( static_cast<int32>( Alpha * Model.Opacity + 0.5f ), 0, 255 ); // 個体の不透明度を一度だけ掛ける。
	const int32 NumForward = Forward.CanDrawForward( Model ) ? Forward.DrawMeshForward( Model, ModelAlpha, bAlphaBlend ) : 0; // 固定した姿勢では、GPU の経路が使えないこともある。
	if ( NumForward >= Model.NumSections )
	{
		return EGeometryCommandResult::Executed;
	}
	// GPU が描けなかった範囲から先は、変形済みの頂点で、CPU の経路で描く（見えている範囲の並びは、同じ）。
	FStaticModelDrawView Deformed;
	TArray<FDrawVertex3D> SkinnedVertices; // 個体を引けない（固定した姿勢）ときは、ビューの骨と重みで、CPU が変形する。
	if ( Handle >= 0 && Models && Models->GetStaticModelDrawView( Handle, Deformed ) )
	{
		return DrawModelViewFrom( Deformed, Alpha, bAlphaBlend, false, NumForward );
	}
	SkinViewOnCpu( Model, SkinnedVertices );
	Deformed = Model;
	Deformed.Vertices = SkinnedVertices.GetData();
	Deformed.NumVertices = SkinnedVertices.Num();
	Deformed.SkinVertices = nullptr;
	Deformed.BoneMatrices = nullptr;
	Deformed.NumBones = 0;
	Deformed.MeshKey = 0; // 変形済みの頂点は、共有しない。
	Deformed.VertexOwner.Reset();
	Deformed.SkinOwner.Reset();
	return DrawModelViewFrom( Deformed, Alpha, bAlphaBlend, false, NumForward );
}

void CGeometryModelCommands::SkinViewOnCpu( const FStaticModelDrawView& Model, TArray<FDrawVertex3D>& OutVertices )
{
	OutVertices.Reset();
	if ( !Model.Vertices || !Model.SkinVertices || !Model.BoneMatrices || Model.NumVertices <= 0 || Model.NumBones <= 0 )
	{
		return;
	}
	OutVertices.SetNum( Model.NumVertices );
	for ( int32 Index = 0; Index < Model.NumVertices; ++Index )
	{
		FDrawVertex3D& Out = OutVertices[Index];
		const FDrawVertex3D& Rest = Model.Vertices[Index];
		const FStaticModelSkinVertex& Skin = Model.SkinVertices[Index];
		Out = Rest; // 色・画像の座標は、そのまま。
		FVector3 Position( 0.0f, 0.0f, 0.0f );
		FVector3 Normal( 0.0f, 0.0f, 0.0f );
		for ( int32 Slot = 0; Slot < 4; ++Slot )
		{
			const float32 Weight = Skin.Weights[Slot];
			if ( !( Weight > 0.0f ) || Skin.Bones[Slot] >= Model.NumBones )
			{
				continue; // 重みが 0 の枠・範囲の外の骨は、効かない。
			}
			const float32* Matrix = Model.BoneMatrices + Skin.Bones[Slot] * 12; // 3 つの列（x・y・z 成分）。1 つの列は、(回転拡大の 3 つ、移動)。
			const float32 X = Rest.Position[0], Y = Rest.Position[1], Z = Rest.Position[2];
			Position.x += ( X * Matrix[0] + Y * Matrix[1] + Z * Matrix[2] + Matrix[3] ) * Weight;
			Position.y += ( X * Matrix[4] + Y * Matrix[5] + Z * Matrix[6] + Matrix[7] ) * Weight;
			Position.z += ( X * Matrix[8] + Y * Matrix[9] + Z * Matrix[10] + Matrix[11] ) * Weight;
			const float32 NX = Rest.Normal[0], NY = Rest.Normal[1], NZ = Rest.Normal[2];
			Normal.x += ( NX * Matrix[0] + NY * Matrix[1] + NZ * Matrix[2] ) * Weight;
			Normal.y += ( NX * Matrix[4] + NY * Matrix[5] + NZ * Matrix[6] ) * Weight;
			Normal.z += ( NX * Matrix[8] + NY * Matrix[9] + NZ * Matrix[10] ) * Weight;
		}
		Normal = Normal.Normalized();
		Out.Position[0] = Position.x;
		Out.Position[1] = Position.y;
		Out.Position[2] = Position.z;
		Out.Normal[0] = Normal.x;
		Out.Normal[1] = Normal.y;
		Out.Normal[2] = Normal.z;
	}
}

EGeometryCommandResult CGeometryModelCommands::DrawModelView( const FStaticModelDrawView& Model, int32 Alpha, bool bAlphaBlend )
{
	FStaticModelDrawView Lower; // 保存済みの個体も、再生するビューのカメラから段を選ぶ。
	const FStaticModelDrawView& Selected = GetLodView( Model, Lower ); // 元のスナップショットを更新せず選んだ形状を借りる。
	if ( IsCulledModel( Selected ) )
	{
		return EGeometryCommandResult::Executed; // 視野の完全に外: 描かずに省く。
	}
	return DrawViewInWorld( Selected, Alpha, bAlphaBlend );
}

EGeometryCommandResult CGeometryModelCommands::DrawViewInWorld( const FStaticModelDrawView& Model, int32 Alpha, bool bAlphaBlend )
{
	if ( Model.SkinVertices )
	{
		return DrawSkinnedView( Model, -1, Alpha, bAlphaBlend ); // 固定した GPU スキニングの姿勢。
	}
	return DrawModelViewFrom( Model, Alpha, bAlphaBlend, true, 0 );
}

bool CGeometryModelCommands::ValidateModelView( const FStaticModelDrawView& Model ) const
{
	if ( Model.NumIndices == 0 && Model.NumSections == 0 )
	{
		return true;
	}
	if ( !Model.Vertices || !Model.Indices || !Model.Sections
		|| Model.NumVertices <= 0 || Model.NumVertices > 786432 || Model.NumIndices <= 0 || Model.NumIndices > 786432 || Model.NumSections <= 0 || Model.NumSections > MaxModelSections
		|| !NMath::IsFinite( Model.Opacity ) || Model.Opacity < 0 || Model.Opacity > 1 )
	{
		return false;
	}
	if ( !AreSectionsValid( Model ) )
	{
		return false;
	}
	for ( int32 Index = 0; Index < Model.NumVertices; ++Index )
	{
		const auto& Vertex = Model.Vertices[Index]; // 数値の検査も描画より前に済ませる。
		if ( !Finite( Vertex.Position ) || !NMath::IsFinite( Vertex.U ) || !NMath::IsFinite( Vertex.V ) )
		{
			return false;
		}
	}
	for ( int32 Index = 0; Index < Model.NumIndices; ++Index )
	{
		if ( Model.Indices[Index] >= static_cast<uint32>( Model.NumVertices ) )
		{
			return false;
		}
	}
	return true;
}

EGeometryCommandResult CGeometryModelCommands::DrawModelViewFrom( const FStaticModelDrawView& Model, int32 Alpha, bool bAlphaBlend, bool bTryForward, int32 FirstSection, bool bValidated )
{
	PROFILE_SCOPE_OWNER( NProfileCategory::Platform, "Draw", "Geometry.ModelView" );
	if ( !bValidated && !ValidateModelView( Model ) ) { return EGeometryCommandResult::Rejected; }
	if ( Model.NumIndices == 0 && Model.NumSections == 0 ) { return EGeometryCommandResult::Executed; }
	if ( Model.Opacity == 0 )
	{
		return EGeometryCommandResult::Executed;
	}
	const int32 ModelAlpha = NMath::Clamp( static_cast<int32>( Alpha * Model.Opacity + 0.5f ), 0, 255 ); // 個体の不透明度を一度だけ掛ける。
	int32 NumForward = FirstSection; // すでに描けた範囲（GPU スキニングの途中から、続きを描くとき）。
	if ( bTryForward )
	{
		NumForward = Forward.CanDrawForward( Model ) ? Forward.DrawMeshForward( Model, ModelAlpha, bAlphaBlend ) : 0; // GPU が変換と光を計算できる範囲は、共有のメッシュで描く。
	}
	bool bSuccess = true; // GPU作成失敗時も配置は復元する。
	for ( int32 SectionIndex = NumForward; SectionIndex < Model.NumSections && bSuccess; ++SectionIndex )
	{
		const auto& Section = Model.Sections[SectionIndex]; // 三角形順を保つ範囲。
		for ( int32 Offset = 0; Offset < Section.NumIndices && bSuccess; )
		{
			const int32 Count = NMath::Min( 65535, Section.NumIndices - Offset ); // 三角形単位でGPU上限以内へ分ける。
			TArray<FDrawVertex3D> Ordered; // 今回の分割だけを所有する。
			Ordered.Reserve( Count );
			bool bUseAlpha = bAlphaBlend || ModelAlpha < 255 || Section.Texture >= 0; // 画像の透明画素も合成する。
			for ( int32 Index = 0; Index < Count; ++Index )
			{
				const auto& Vertex = Model.Vertices[Model.Indices[Section.FirstIndex + Offset + Index]]; // 検査済みの参照。
				Ordered.Add( Vertex );
				bUseAlpha = bUseAlpha || Vertex.Diffuse[3] < 255;
			}
			bSuccess = Submitter.Submit( Ordered, EGeometryTopology::Triangles, FDrawRgb(), ModelAlpha, bUseAlpha, Section.Texture, true, false );
			Offset += Count;
		}
	}
	if ( !bSuccess )
	{
		return EGeometryCommandResult::Rejected;
	}
	return EGeometryCommandResult::Executed;
}
