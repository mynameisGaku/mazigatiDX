// SPDX-License-Identifier: MIT
#include "GeometryForwardMesh.h"
#include "Library/Core/Profiler/ProfilerScope.h"
#include "Library/Core/Memory/Memory.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Core/Render/GraphicsPipelineDraw.h"
#include "Library/Core/Render/StaticModelMeshletData.h"
#include "Library/Core/Interfaces/Asset/ModelBackend.h"
#include "Library/Framework/Render/Draw/DrawModelFrameOverrideScope.h"
#include "Library/Framework/Render/Draw/DrawModelFramePoseData.h"
#include "Library/Framework/Render/Draw/DrawRibbonMesh.h"
#include "Library/Platform/Render/Geometry/GeometryCommandHelpers.h"
#include "Library/Platform/Render/Geometry/GeometryQuadBuilder.h"
#include "Library/Platform/Render/Geometry/GeometryShapeBuilder.h"
#include "Library/Platform/System/BackendSupport.h"
#include "Library/Platform/System/CommandLine.h"

CGeometryForwardMesh::CGeometryForwardMesh( FGeometryExecution& InRun )
	: Run( InRun )
	, Geometry( Run.Geometry )
	, World( Run.World )
	, Camera( Run.Camera )
	, State( Run.State )
	, Lighting( Run.Lighting )
	, Fog( Run.Fog )
	, HeightFog( Run.HeightFog )
	, TextureTransform( Run.TextureTransform )
	, ShaderSource( Run.ShaderSource )
	, bUseForwardPath( Run.bUseForwardPath )
	, bShadowCasting( Run.bShadowCasting )
	, LightViewProjection( Run.LightViewProjection )
	, ShadowSlotMaps( Run.ShadowSlotMaps )
	, ReceiverSlot( Run.ReceiverSlot )
{
}

void CGeometryForwardMesh::FillLightConstants( float32* Constants, FDrawRgb Bright ) const
{
	// 光・材質・カメラ（b6）。並びは、シェーダーの cbPixelLight と同じ（先頭の 7 つ + ライトごとに 7 つの float4）。
	FLight Active[FLight::MaxActiveLights];
	const int32 NumLights = Lighting.CollectActiveLights( Active );
	const FSurfaceMaterial& Material = Lighting.GetMaterial();
	const FLightingOptions& Options = Lighting.GetOptions();
	const FColor GlobalAmbient = Lighting.GetAmbient();
	const auto Set = [&]( int32 Index, float32 X, float32 Y, float32 Z, float32 W )
	{
		Constants[Index * 4] = X;
		Constants[Index * 4 + 1] = Y;
		Constants[Index * 4 + 2] = Z;
		Constants[Index * 4 + 3] = W;
	};
	Set( 0, Camera.Position.x, Camera.Position.y, Camera.Position.z, static_cast<float32>( NumLights ) );
	Set( 1, Material.Emissive.r + Material.Ambient.r * GlobalAmbient.r, Material.Emissive.g + Material.Ambient.g * GlobalAmbient.g, Material.Emissive.b + Material.Ambient.b * GlobalAmbient.b, 0.0f );
	Set( 2, Material.Diffuse.r, Material.Diffuse.g, Material.Diffuse.b, Material.bUseVertexDiffuse ? 1.0f : 0.0f );
	Set( 3, Material.Specular.r, Material.Specular.g, Material.Specular.b, Material.bUseVertexSpecular ? 1.0f : 0.0f );
	Set( 4, Material.Ambient.r, Material.Ambient.g, Material.Ambient.b, Material.Shininess );
	Set( 5, Options.bUseSpecular ? 1.0f : 0.0f, Options.bWrapLighting ? 1.0f : 0.0f, Options.bIgnoreSurfaceAngle ? 1.0f : 0.0f, 0.0f );
	Set( 6, Bright.R / 255.0f, Bright.G / 255.0f, Bright.B / 255.0f, 1.0f );
	for ( int32 Index = 0; Index < NumLights; ++Index )
	{
		const FLight& Light = Active[Index];
		const FVector3 Direction = Light.Direction.Normalized(); // 向きは、長さを問わない値なので、正規化して渡す。
		const int32 Base = 7 + Index * 7;
		Set( Base, Light.Position.x, Light.Position.y, Light.Position.z, Light.Type == EDrawLightType::Directional ? 0.0f : Light.Type == EDrawLightType::Point ? 1.0f : 2.0f );
		Set( Base + 1, Direction.x, Direction.y, Direction.z, Light.Range );
		Set( Base + 2, Light.ConstantAttenuation, Light.LinearAttenuation, Light.QuadraticAttenuation, NMath::Cos( Light.OuterAngle * 0.5f ) );
		Set( Base + 3, NMath::Cos( Light.InnerAngle * 0.5f ), static_cast<float32>( Light.ShadowMapSlots ), 0.0f, 0.0f );
		Set( Base + 4, Light.Diffuse.r, Light.Diffuse.g, Light.Diffuse.b, 0.0f );
		Set( Base + 5, Light.Specular.r, Light.Specular.g, Light.Specular.b, 0.0f );
		Set( Base + 6, Light.Ambient.r, Light.Ambient.g, Light.Ambient.b, 0.0f );
	}
}

bool CGeometryForwardMesh::CanDrawForward() const
{
	static const bool bEnabledByCommandLine = !NCommandLine::HasFlag( "no-gpu-forward" ); // 比べるための切り替え（--no-gpu-forward で、従来の CPU の経路にする）。
	return bEnabledByCommandLine && ShaderSource != nullptr && Geometry != nullptr
		&& Camera.IsValid() && Geometry->GetWidth() > 0 && Geometry->GetHeight() > 0 && bUseForwardPath;
}

bool CGeometryForwardMesh::CanDrawForward( const FStaticModelDrawView& Model ) const
{
	return CanDrawForward() && Model.MeshKey != 0 && Model.NumVertices <= static_cast<int32>( NGraphicsPipelineLimits::MaxRegisteredVertices ); // 共有メッシュ（登録するメッシュ）の上限。
}

int32 CGeometryForwardMesh::DrawMeshForward( const FStaticModelDrawView& Model, int32 ModelAlpha, bool bAlphaBlend, bool bInferAlpha, FDrawRgb Bright, bool bLit, bool bTransient )
{
	if ( bShadowCasting )
	{
		return DrawShadowDepth( Model, ModelAlpha, bTransient );
	}
	PROFILE_SCOPE_OWNER( NProfileCategory::Platform, "Draw", "Geometry.ForwardMesh" );
	FForwardMeshDraw Draw; // 個体の行列と、各範囲で共通する描画値。
	PrepareMatrices( Draw.ClipMatrix, Draw.World, Draw.NormalMatrix );
	PrepareMeshDraw( Draw, Model, ModelAlpha, Bright, bLit, bTransient );
	bool bAnyTranslucent = false; // 頂点のアルファが 1 未満のものがあれば、合成して描く（画像の透明画素と同じ）。
	for ( int32 Index = 0; Index < Model.NumVertices && !bAnyTranslucent; ++Index )
	{
		bAnyTranslucent = Model.Vertices[Index].Diffuse[3] < 255;
	}
	const bool bUseMeshlets = Model.MeshletData && Model.bRigidSharedGeometry && Model.VertexOwner && !bTransient && !bAlphaBlend && !bAnyTranslucent && ModelAlpha == 255 && State.bTestDepth && State.bWriteDepth && !( Run.Occlusion && Run.bOcclusionCulling ); // 固定した不透明描画で、小分けした添字を使えるか。
	const TArrayView<const FStaticModelMeshlet> Meshlets = bUseMeshlets ? TArrayView<const FStaticModelMeshlet>( Model.MeshletData->Meshlets ) : TArrayView<const FStaticModelMeshlet>(); // 元の材質順に並んだまとまり。
	static const bool bMeshletCones = NCommandLine::HasFlag( "meshlet-cone-culling" ); // 法線の範囲から表裏も判定する試験経路。
	static const bool bMeshletDepth = NCommandLine::HasFlag( "meshlet-hiz-culling" ); // 同じパスの保持深度を使う試験経路。
	static const bool bMeshletFrustum = bMeshletCones || bMeshletDepth || NCommandLine::HasFlag( "meshlet-frustum-culling" ); // 両方の試験経路で同じ視錐台判定を使う。
	Draw.bCullMeshlets = bMeshletFrustum && Run.bViewCulling;
	Draw.bCullMeshletsWithDepth = bMeshletDepth && Run.bViewCulling;
	Draw.bCullMeshletNormalCones = bMeshletCones && Run.bViewCulling && State.Culling != EGeometryCulling::None;
	int32 MeshletIndex = 0; // 次の材質のまとまりの先頭。材質ごとに最初から探さない。
	int32 NumDrawn = 0;
	for ( int32 SectionIndex = 0; SectionIndex < Model.NumSections; ++SectionIndex )
	{
		const FStaticModelDrawSection& Section = Model.Sections[SectionIndex];
		Draw.FirstIndex = Section.FirstIndex;
		Draw.IndexCount = Section.NumIndices;
		Draw.Texture = Section.Texture;
		Draw.State = State;
		Draw.State.Topology = EGeometryTopology::Triangles;
		Draw.State.bAlphaBlend = bAlphaBlend || ( bInferAlpha && ( ModelAlpha < 255 || Section.Texture >= 0 || bAnyTranslucent ) );
		const int32 FirstMeshlet = MeshletIndex; // 現在の材質のまとまりの先頭。
		while ( MeshletIndex < Meshlets.Num() && Meshlets[MeshletIndex].SectionIndex == SectionIndex )
		{
			++MeshletIndex;
		}
		Draw.Meshlets = {};
		if ( MeshletIndex - FirstMeshlet > 1 )
		{
			FTextureDrawView Image; // 画像がある材質では、現在の全画素が不透明かも確かめる。
			if ( Section.Texture < 0 || ( State.Blend == EGeometryBlend::Alpha && State.AddressU != EGeometryTextureAddress::Border && State.AddressV != EGeometryTextureAddress::Border && Run.Textures && Run.Textures->GetTextureDrawView( Section.Texture, Image ) && Image.bFullyOpaque ) )
			{
				Draw.Meshlets = Meshlets.Slice( FirstMeshlet, MeshletIndex - FirstMeshlet );
			}
		}
		if ( !ShaderSource->DrawForwardMesh( Draw, *Geometry ) )
		{
			break; // 描けなかった範囲から先は、CPU の経路で描く。
		}
		++NumIndividualDraws;
		++NumDrawn;
	}
	return NumDrawn;
}

// 個体ごとに必要な行列は、従来の Forward と同じ式で求める。
void CGeometryForwardMesh::PrepareInstance( FForwardMeshInstance& Instance ) const
{
	PrepareMatrices( Instance.ClipMatrix, Instance.World, Instance.NormalMatrix );
}

// 個別の描画とグループで、配置の計算と書き込みを共有する。
void CGeometryForwardMesh::PrepareMatrices( float32 ( &ClipMatrix )[16], float32 ( &WorldMatrix )[16], float32 ( &Normals )[16] ) const
{
	const FCameraViewport Viewport = { Geometry->GetWidth(), Geometry->GetHeight() };
	const FMatrix4x4 Transform = World * Camera.GetViewMatrix() * Camera.GetProjectionMatrix( Viewport ); // ローカルからクリップへの変換。
	const float32 ShiftX = 2.0f * Camera.ScreenOffset.x / Viewport.Width, ShiftY = 2.0f * Camera.ScreenOffset.y / Viewport.Height; // 画面のずれ（クリップ座標の x・y に w の倍数を足す）。
	FMatrix4x4 Clip = Transform;
	for ( int32 Row = 0; Row < 4; ++Row )
	{
		Clip.m[Row][0] = Transform.m[Row][0] + ShiftX * Transform.m[Row][3];
		Clip.m[Row][1] = Transform.m[Row][1] - ShiftY * Transform.m[Row][3];
	}
	FMatrix4x4 NormalMatrix = World; // 法線は、逆行列の転置で変換する（一様でない拡大でも、面に垂直なまま）。逆行列が無いときは、そのままの変換。
	FMatrix4x4 InverseWorld;
	if ( World.TryInverse( InverseWorld ) )
	{
		NormalMatrix = InverseWorld.Transposed();
	}
	FMemory::Memcpy( ClipMatrix, Clip.m, sizeof( ClipMatrix ) );
	FMemory::Memcpy( WorldMatrix, World.m, sizeof( WorldMatrix ) );
	FMemory::Memcpy( Normals, NormalMatrix.m, sizeof( Normals ) );
}

// 光・カメラ・フォグ・画像の設定を、範囲の選択より先に求める。
void CGeometryForwardMesh::PrepareMeshDraw( FForwardMeshDraw& Draw, const FStaticModelDrawView& Model, int32 ModelAlpha, FDrawRgb Bright, bool bLit, bool bTransient ) const
{
	FillLightConstants( Draw.Lighting, Bright ); // 呼び出し側の描画規約に合わせた明るさ。
	if ( TextureTransform.Enabled != 0 )
	{
		Draw.UvTransform[0] = TextureTransform.ScaleU;
		Draw.UvTransform[1] = TextureTransform.ScaleV;
		Draw.UvTransform[2] = TextureTransform.CenterU;
		Draw.UvTransform[3] = TextureTransform.CenterV;
		Draw.UvTransform[4] = TextureTransform.TranslationU;
		Draw.UvTransform[5] = TextureTransform.TranslationV;
		Draw.UvTransform[6] = NMath::Sin( TextureTransform.Rotation );
		Draw.UvTransform[7] = NMath::Cos( TextureTransform.Rotation );
	}
	const FMatrix4x4 FogView = Camera.GetViewMatrix(); // 距離フォグの基準となるカメラの奥行き。
	for ( int32 Row = 0; Row < 4; ++Row )
	{
		Draw.Fog[Row] = FogView.m[Row][2];
	}
	const auto SetFog = [&]( int32 Offset, const FDrawFogData& Value )
	{
		Draw.Fog[Offset] = Value.Start;
		Draw.Fog[Offset + 1] = Value.End;
		Draw.Fog[Offset + 2] = Value.Density;
		Draw.Fog[Offset + 3] = static_cast<float32>( Value.Mode );
		Draw.Fog[Offset + 4] = Value.Color.R / 255.0f;
		Draw.Fog[Offset + 5] = Value.Color.G / 255.0f;
		Draw.Fog[Offset + 6] = Value.Color.B / 255.0f;
	};
	SetFog( 4, Fog );
	SetFog( 12, HeightFog );
	// 影を受ける描画は、影の絵と比べる（従来の CPU の経路と同じく、画素ごとの光とフォグは使わない）。
	FMatrix4x4 ReceiverViewProjection;
	float32 ReceiverAdjust = 0.0f;
	int32 ReceiverWidth = 0, ReceiverHeight = 0;
	const bool bReceive = bLit && Lighting.IsEnabled() && ReceiverSlot >= 0 && ShaderSource->GetShadowPass( ShadowSlotMaps[ReceiverSlot], ReceiverViewProjection, ReceiverAdjust, ReceiverWidth, ReceiverHeight ) && ReceiverWidth > 0 && ReceiverHeight > 0;
	if ( bReceive )
	{
		Draw.ShadowMap = ShadowSlotMaps[ReceiverSlot];
		Draw.ShadowMask = 1 << ReceiverSlot;
		FMemory::Memcpy( Draw.LightViewProjection, ReceiverViewProjection.m, sizeof( Draw.LightViewProjection ) );
		Draw.ShadowParams[0] = static_cast<float32>( ReceiverWidth );
		Draw.ShadowParams[1] = static_cast<float32>( ReceiverHeight );
		Draw.ShadowParams[2] = ReceiverAdjust;
		Draw.Fog[7] = 0.0f; // 距離のフォグの方式（なし）。
		Draw.Fog[15] = 0.0f; // 高さのフォグの方式（なし）。
	}
	// 従来の経路と同じく、フォグ併用時は頂点照明を選ぶ。
	Draw.bPixelLighting = bLit && Lighting.IsEnabled() && Lighting.GetOptions().bPixelLighting && Fog.Mode == 0 && HeightFog.Mode == 0 && !bReceive;
	Draw.bTransient = bTransient;
	Draw.MeshKey = bTransient ? 0 : Model.MeshKey;
	Draw.MeshVersion = Model.MeshVersion;
	Draw.Vertices = Model.Vertices;
	Draw.NumVertices = Model.NumVertices;
	Draw.Indices = Model.Indices;
	Draw.NumIndices = Model.NumIndices;
	Draw.SkinVertices = Model.SkinVertices; // GPU スキニング（無ければ nullptr）
	Draw.BoneMatrices = Model.BoneMatrices;
	Draw.NumBones = Model.NumBones;
	Draw.BoneMatricesOwner = Model.SkinOwner;
	Draw.AlphaScale = static_cast<float32>( ModelAlpha ) / 255.0f;
	Draw.bLit = bLit && Lighting.IsEnabled();
}

// 不透明で深度を通常どおり書く固定形状だけを、同じ描画へまとめる。
bool CGeometryForwardMesh::CanDrawRigidInstances( const FStaticModelDrawView& Model ) const
{
	return CanDrawForward( Model ) && ShaderSource->SupportsForwardMeshInstancing() && !bShadowCasting && ReceiverSlot < 0
		&& State.bTestDepth && State.bWriteDepth && ( State.Compare == EGeometryCompare::Less || State.Compare == EGeometryCompare::LessEqual )
		&& State.DepthBias == 0 && State.MaxAnisotropy <= 1 && State.AddressU == State.AddressV && !State.Mask.IsActive();
}

// 個体で異なる行列を除き、範囲と GPU の描画値を 1 回だけ作る。
void CGeometryForwardMesh::PrepareRigidInstanceDraw( const FStaticModelDrawView& Model, FForwardMeshDraw& Draw ) const
{
	PrepareMeshDraw( Draw, Model, 255, FDrawRgb(), true, false );
	Draw.FirstIndex = 0; // 検証済みの連続した材質範囲を、添字の順序を保ってつなぐ。
	Draw.IndexCount = Model.NumIndices;
	Draw.Texture = NMath::Max( -1, Model.Sections[0].Texture ); // 確認済みの共通画像。画像なしの値は -1 にそろえる。
	Draw.State = State;
	Draw.State.Topology = EGeometryTopology::Triangles;
	Draw.State.bAlphaBlend = Draw.Texture >= 0; // 画像付きの個別描画と同じ合成設定を保つ。
}

// まとめて描けない場合も、最初に計算した行列をそのまま提出する。
bool CGeometryForwardMesh::DrawPreparedInstance( FForwardMeshDraw& Draw, const FForwardMeshInstance& Instance )
{
	FMemory::Memcpy( Draw.ClipMatrix, Instance.ClipMatrix, sizeof( Draw.ClipMatrix ) );
	FMemory::Memcpy( Draw.World, Instance.World, sizeof( Draw.World ) );
	FMemory::Memcpy( Draw.NormalMatrix, Instance.NormalMatrix, sizeof( Draw.NormalMatrix ) );
	if ( !ShaderSource->DrawForwardMesh( Draw, *Geometry ) )
	{
		return false;
	}
	++NumIndividualDraws;
	return true;
}

int32 CGeometryForwardMesh::DrawShadowDepth( const FStaticModelDrawView& Model, int32 ModelAlpha, bool bTransient )
{
	PROFILE_SCOPE_OWNER( NProfileCategory::Platform, "Draw", "Geometry.ShadowCasterForward" );
	const FMatrix4x4 Clip = World * LightViewProjection; // ローカルから、光のクリップ座標への変換（従来の CPU の経路と同じ。画面のずれは掛けない）。
	FForwardMeshDraw Draw;
	FMemory::Memcpy( Draw.ClipMatrix, Clip.m, sizeof( Draw.ClipMatrix ) );
	FMemory::Memcpy( Draw.World, World.m, sizeof( Draw.World ) );
	Draw.bDepthOnly = true;
	Draw.bTransient = bTransient;
	Draw.MeshKey = bTransient ? 0 : Model.MeshKey;
	Draw.MeshVersion = Model.MeshVersion;
	Draw.Vertices = Model.Vertices;
	Draw.NumVertices = Model.NumVertices;
	Draw.Indices = Model.Indices;
	Draw.NumIndices = Model.NumIndices;
	Draw.SkinVertices = Model.SkinVertices; // GPU スキニング（無ければ nullptr）
	Draw.BoneMatrices = Model.BoneMatrices;
	Draw.NumBones = Model.NumBones;
	Draw.BoneMatricesOwner = Model.SkinOwner;
	Draw.State.Topology = EGeometryTopology::Triangles;
	Draw.State.bTestDepth = true;
	Draw.State.bWriteDepth = true;
	Draw.State.Compare = EGeometryCompare::LessEqual;
	Draw.State.Culling = EGeometryCulling::None; // 裏表に関係なく、影を落とす。
	Draw.State.bAlphaBlend = false;
	int32 NumDrawn = 0;
	for ( int32 SectionIndex = 0; SectionIndex < Model.NumSections; ++SectionIndex )
	{
		const FStaticModelDrawSection& Section = Model.Sections[SectionIndex];
		if ( Section.Texture >= 0 || ModelAlpha < 250 )
		{
			++NumDrawn; // 影を落とさない範囲（画像つき・半透明）。
			continue;
		}
		Draw.FirstIndex = Section.FirstIndex;
		Draw.IndexCount = Section.NumIndices;
		if ( !ShaderSource->DrawForwardMesh( Draw, *Geometry ) )
		{
			break; // 描けなかった範囲から先は、CPU の経路で描く。
		}
		++NumDrawn;
	}
	return NumDrawn;
}
