// SPDX-License-Identifier: MIT
#include "StaticModelPassMesh.h"
#include "Library/Core/Interfaces/Render/ITextureDrawSource.h"
#include "Library/Core/Render/GraphicsPipelineDraw.h"
#include "Library/Core/Render/StaticModelLodBinding.h"
#include "Library/Core/Render/StaticModelLodLevel.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Mesh/ShaderMeshSnapshot.h"
#include "Library/Framework/Render/Mesh/StaticModelLod.h"

// 各パスで共有する、登録順の材質と固定形状。
struct FStaticModelPassMeshData
{
	// 同じ画像を使う連続した三角形と、命令サイズに合わせた分割。
	struct FSection
	{
		int32 MaterialIndex = INDEX_NONE; // 元モデルの材質番号。
		FImageHandle Texture; // 元モデルが所有する画像。未指定は頂点色だけで描く。
		float32 OpacityCutoff = -1.0f; // 負なら不透明、それ以外は画素を残す被覆率の下限。
		FVector3 Center; // この材質の三角形を囲む局所座標の箱の中心。
		int64 NumWords = 0; // この範囲が使用する命令容量。末尾の画像解除は別に数える。
		bool bTranslucent = false; // トランスルーセント（滑らかに透ける）材質として指定された範囲。
		TArray<FShaderMeshSnapshot> Meshes; // この範囲を覆う三角形。元の順を保つ。
	};
	// 同じ詳細度の全材質を一緒に記録するための情報。
	struct FLevel
	{
		TArray<FSection> Sections; // 登録順の材質範囲。
		int64 NumWords = 0; // 画像・シェーダーの切り替えを含む命令全体の容量。
		bool bHasTranslucent = false; // 一括記録の代わりに範囲ごとの分類と並べ替えが必要な段。
		bool bHasMask = false; // この段の一部に、切り抜き用の画素シェーダーが必要。
	};
	FStaticModelDrawView Base; // 選択に使う境界と、全段の画像の寿命。
	TArray<FLevel> Levels; // 段0は元の形状。
};

namespace
{
	constexpr int32 ShaderWords = 1 + sizeof( FDrawUseShaderData ) / sizeof( uint32 ); // 画素シェーダーを切り替える命令。
	constexpr int32 TextureWords = 1 + sizeof( FDrawShaderTextureData ) / sizeof( uint32 ); // 一つの画像段を設定・解除する命令。

	// モデルの材質色・法線・画像座標を、両方のパスが同じ意味で読む頂点へ写す。
	FShaderVertex3D MakeVertex( const FDrawVertex3D& Input )
	{
		FShaderVertex3D Vertex = FShaderVertex3D::Make( FVector3( Input.Position[0], Input.Position[1], Input.Position[2] ), FVector3( Input.Normal[0], Input.Normal[1], Input.Normal[2] ), FColor32( Input.Diffuse[0], Input.Diffuse[1], Input.Diffuse[2], Input.Diffuse[3] ), Input.U, Input.V ); // 基本の頂点属性。
		Vertex.Specular = FColor32( Input.Specular[0], Input.Specular[1], Input.Specular[2], Input.Specular[3] );
		Vertex.SubU = Input.SubU;
		Vertex.SubV = Input.SubV;
		return Vertex;
	}

	// 未指定材質は全画素が不透明な元画像だけを許す。明示した切り抜きには画像のアルファも使える。
	bool CanDrawSection( const FStaticModelDrawSection& Section, ITextureDrawSource* Textures )
	{
		if ( Section.OpacityCutoff != -1.0f && ( !NMath::IsFinite( Section.OpacityCutoff ) || Section.OpacityCutoff < 0.0f || Section.OpacityCutoff > 1.0f ) )
		{
			return false;
		}
		if ( Section.bTranslucent && Section.OpacityCutoff >= 0.0f )
		{
			return false;
		}
		if ( Section.Texture < 0 )
		{
			return true;
		}
		FTextureDrawView Image; // 現在登録されている全ミップの不透明判定と画像範囲。
		return Textures && Textures->GetTextureDrawView( Section.Texture, Image ) && ( Section.bTranslucent || Section.OpacityCutoff >= 0.0f || Image.bFullyOpaque ) && Image.Binding && Image.Width > 0 && Image.Height > 0 && Image.UvRect[0] == 0.0f && Image.UvRect[1] == 0.0f && Image.UvRect[2] == 1.0f && Image.UvRect[3] == 1.0f;
	}

	// 同じ不変形状・版を保持し、前回と同じ画像を現在も描けるか確かめる。
	bool MatchesLevel( const FStaticModelDrawView& Old, const FStaticModelDrawView& View, const FStaticModelPassMeshData::FLevel& Level, ITextureDrawSource* Textures )
	{
		if ( !View.bRigidSharedGeometry || !View.HasOwnedGeometry() || View.SkinVertices || View.BoneMatrices || View.NumBones != 0 || Old.Vertices != View.Vertices || Old.Indices != View.Indices || Old.Sections != View.Sections || Old.MeshKey != View.MeshKey || Old.MeshVersion != View.MeshVersion || Old.NumVertices != View.NumVertices || Old.NumIndices != View.NumIndices || Level.Sections.Num() != View.NumSections || Old.bHasBounds != View.bHasBounds )
		{
			return false;
		}
		if ( View.bHasBounds && ( FMemory::Memcmp( Old.BoundsMin, View.BoundsMin, sizeof( Old.BoundsMin ) ) || FMemory::Memcmp( Old.BoundsMax, View.BoundsMax, sizeof( Old.BoundsMax ) ) ) )
		{
			return false;
		}
		for ( int32 Index = 0; Index < View.NumSections; ++Index )
		{
			const FStaticModelDrawSection& Current = View.Sections[Index]; // 画像や閾値は、頂点版が同じまま更新されることがある。
			if ( Current.MaterialIndex != Level.Sections[Index].MaterialIndex || Current.Texture != Level.Sections[Index].Texture.Value || Current.bTranslucent != Level.Sections[Index].bTranslucent || Current.OpacityCutoff != Level.Sections[Index].OpacityCutoff || !CanDrawSection( Current, Textures ) )
			{
				return false;
			}
		}
		return true;
	}

	// 一段の材質と、各範囲が参照する頂点だけを変換する。失敗時は作成元が段全体を破棄する。
	bool BuildLevel( const FStaticModelDrawView& View, ITextureDrawSource* Textures, FStaticModelPassMeshData::FLevel& Out )
	{
		if ( !View.bRigidSharedGeometry || !View.HasOwnedGeometry() || View.SkinVertices || View.BoneMatrices || View.NumBones != 0 || View.NumVertices > static_cast<int32>( NGraphicsPipelineLimits::MaxRegisteredVertices ) || View.NumIndices > static_cast<int32>( NGraphicsPipelineLimits::MaxRegisteredIndices ) || View.NumSections > View.NumIndices / 3 )
		{
			return false;
		}
		TArray<int32> LocalBySource; // 参照元の頂点番号から、今回の部分に詰めた番号を引く。
		LocalBySource.SetNum( View.NumVertices, INDEX_NONE );
		TArray<uint32> UsedSources; // 部分の変換後に番号を解除する頂点。
		TArray<FShaderVertex3D> Vertices; // 現在の部分に必要な頂点だけを保持する。
		TArray<uint32> Indices; // 元の三角形の順で並べた部分内の添字。
		int32 First = 0; // 次の材質範囲が始まるべき位置。
		for ( const FStaticModelDrawSection& Source : TArrayView<const FStaticModelDrawSection>( View.Sections, View.NumSections ) )
		{
			if ( Source.FirstIndex != First || Source.NumIndices <= 0 || Source.NumIndices % 3 != 0 || Source.NumIndices > View.NumIndices - First )
			{
				return false;
			}
			FStaticModelPassMeshData::FSection Section; // 完成した範囲だけを段に追加する。
			Section.MaterialIndex = Source.MaterialIndex;
			Section.Texture = FImageHandle( Source.Texture );
			if ( !CanDrawSection( Source, Textures ) )
			{
				return false;
			}
			Section.OpacityCutoff = Source.OpacityCutoff;
			Section.bTranslucent = Source.bTranslucent;
			Out.bHasTranslucent |= Section.bTranslucent;
			FVector3 Min( TNumericLimits<float32>::Max() ); // この範囲が参照する頂点だけを囲む下限。
			FVector3 Max( -TNumericLimits<float32>::Max() ); // 頂点を命令に分割しても範囲全体の上限を保つ。
			if ( Section.OpacityCutoff >= 0.0f )
			{
				Out.bHasMask = true;
				Section.NumWords += 1 + ( sizeof( FDrawShaderConstantsData ) + sizeof( FVector4 ) ) / sizeof( uint32 );
			}
			const int32 End = First + Source.NumIndices; // 検査済みの範囲終端。
			Section.NumWords += ShaderWords + TextureWords;
			while ( First < End )
			{
				const int32 Count = NMath::Min( End - First, static_cast<int32>( NGraphicsPipelineLimits::MaxTransientIndices ) ); // 三角形境界で準備時の一時配列を制限する。
				for ( const uint32 Index : TArrayView<const uint32>( View.Indices + First, Count ) )
				{
					if ( Index >= static_cast<uint32>( View.NumVertices ) )
					{
						return false;
					}
					int32& Local = LocalBySource[Index]; // 範囲をまたいで共有する頂点も、各部分で一度だけ変換する。
					if ( Local == INDEX_NONE )
					{
						if ( !Section.bTranslucent && Section.OpacityCutoff < 0.0f && View.Vertices[Index].Diffuse[3] != 255 )
						{
							return false;
						}
						Local = Vertices.Add( MakeVertex( View.Vertices[Index] ) );
						Min = FVector3::Min( Min, Vertices[Local].Position );
						Max = FVector3::Max( Max, Vertices[Local].Position );
						UsedSources.Add( Index );
					}
					Indices.Add( static_cast<uint32>( Local ) );
				}
				FShaderMeshSnapshot Mesh = FShaderMeshSnapshot::Create( Vertices, Indices ); // 32bitの元添字を、描画命令が受け取れるサイズへ分ける。
				if ( !Mesh.IsValid() )
				{
					return false;
				}
				Section.NumWords += Mesh.GetNumWords();
				Section.Meshes.Add( MoveTemp( Mesh ) );
				for ( const uint32 Used : UsedSources )
				{
					LocalBySource[Used] = INDEX_NONE;
				}
				UsedSources.Reset();
				Vertices.Reset();
				Indices.Reset();
				First += Count;
			}
			Section.Center = Min * 0.5f + Max * 0.5f;
			Out.NumWords += Section.NumWords;
			Out.Sections.Add( MoveTemp( Section ) );
		}
		Out.NumWords += TextureWords; // 最後の画像を次の描画へ持ち越さない。
		return First == View.NumIndices && Out.NumWords <= TNumericLimits<int32>::Max();
	}
}

FStaticModelPassMesh FStaticModelPassMesh::Create( const FStaticModelDrawView& Base, ITextureDrawSource* Textures )
{
	if ( Base.Opacity != 1.0f || ( Base.LodLevels && Base.LodLevels->Num() > FStaticModelLodBinding::MaxLevels ) )
	{
		return {};
	}
	auto Prepared = MakeShared<FStaticModelPassMeshData>(); // 全段の検査が終わるまで公開しない。
	Prepared->Base = Base;
	if ( Base.LodLevels )
	{
		// 登録元が段を組み直しても、準備済みの材質命令・切り替え境界・画像の所有を同じ版に保つ。
		Prepared->Base.LodLevels = MakeShared<TArray<FStaticModelLodLevel>>( *Base.LodLevels );
	}
	Prepared->Levels.SetNum( 1 + ( Base.LodLevels ? Base.LodLevels->Num() : 0 ) );
	if ( !BuildLevel( Base, Textures, Prepared->Levels[0] ) )
	{
		return {};
	}
	float32 Previous = 0.0f; // 直前の切り替え境界。登録と同じく厳密に降順にする。
	for ( int32 Index = 1; Index < Prepared->Levels.Num(); ++Index )
	{
		const FStaticModelLodLevel& Lod = ( *Prepared->Base.LodLevels )[Index - 1]; // 下位段の個体不透明度は基準個体から引き継ぐ。
		if ( !Lod.IsOwnedRigidView() || !( Lod.BelowScreenHeight > 0.0f && Lod.BelowScreenHeight <= 1.0f ) || ( Index > 1 && Lod.BelowScreenHeight >= Previous ) || !BuildLevel( Lod.View, Textures, Prepared->Levels[Index] ) )
		{
			return {};
		}
		Previous = Lod.BelowScreenHeight;
	}
	FStaticModelPassMesh Result; // 完成した値は読み取り専用で共有する。
	Result.Data = MoveTemp( Prepared );
	return Result;
}

bool FStaticModelPassMesh::CanReuse( const FStaticModelDrawView& Base, ITextureDrawSource* Textures ) const
{
	const int32 NumLods = Base.LodLevels ? Base.LodLevels->Num() : 0; // 新しい登録の下位段の数。
	if ( !Data || Base.Opacity != 1.0f || NumLods != Data->Levels.Num() - 1 || !MatchesLevel( Data->Base, Base, Data->Levels[0], Textures ) )
	{
		return false;
	}
	for ( int32 Index = 0; Index < NumLods; ++Index )
	{
		const FStaticModelLodLevel& NewLod = ( *Base.LodLevels )[Index]; // 登録元が再設定した現在の段。
		const FStaticModelLodLevel& OldLod = ( *Data->Base.LodLevels )[Index]; // 準備時に保持した独立した段の一覧。
		if ( !NewLod.IsOwnedRigidView() || OldLod.BelowScreenHeight != NewLod.BelowScreenHeight || !MatchesLevel( OldLod.View, NewLod.View, Data->Levels[Index + 1], Textures ) )
		{
			return false;
		}
	}
	return true;
}

int32 FStaticModelPassMesh::GetNumLevels() const
{
	return Data ? Data->Levels.Num() : 0;
}

int32 FStaticModelPassMesh::SelectLevel( const FMatrix4x4& World, const FCamera& Camera ) const
{
	if ( !Data || Data->Levels.Num() < 2 )
	{
		return 0;
	}
	return NStaticModelLod::ResolveLevel( Data->Base, World, NStaticModelLod::BuildViewProjection( Camera ) );
}

int32 FStaticModelPassMesh::GetNumSections( int32 Level ) const
{
	return Data && Data->Levels.IsValidIndex( Level ) ? Data->Levels[Level].Sections.Num() : 0;
}

int32 FStaticModelPassMesh::GetSectionMaterial( int32 Level, int32 Section ) const
{
	return Section >= 0 && Section < GetNumSections( Level ) ? Data->Levels[Level].Sections[Section].MaterialIndex : INDEX_NONE;
}

TArrayView<const FShaderMeshSnapshot> FStaticModelPassMesh::GetSectionMeshes( int32 Level, int32 Section ) const
{
	return Section >= 0 && Section < GetNumSections( Level ) ? TArrayView<const FShaderMeshSnapshot>( Data->Levels[Level].Sections[Section].Meshes ) : TArrayView<const FShaderMeshSnapshot>();
}

bool FStaticModelPassMesh::HasTranslucentSection( int32 Level ) const
{
	return Data && Data->Levels.IsValidIndex( Level ) && Data->Levels[Level].bHasTranslucent;
}

bool FStaticModelPassMesh::IsSectionTranslucent( int32 Level, int32 Section ) const
{
	return Section >= 0 && Section < GetNumSections( Level ) && Data->Levels[Level].Sections[Section].bTranslucent;
}

FVector3 FStaticModelPassMesh::GetSectionCenter( int32 Level, int32 Section ) const
{
	return Section >= 0 && Section < GetNumSections( Level ) ? Data->Levels[Level].Sections[Section].Center : FVector3::Zero;
}

bool FStaticModelPassMesh::CanRecord( int64 UsedWords, FShaderHandle SolidPixel, FShaderHandle TexturedPixel, int32 TextureStage, int32 Level, FShaderHandle MaskedPixel, int32 SectionIndex ) const
{
	if ( !Data || !Data->Levels.IsValidIndex( Level ) || !SolidPixel.IsValid() || SolidPixel.Stage != EShaderStage::Pixel || !TexturedPixel.IsValid() || TexturedPixel.Stage != EShaderStage::Pixel || TextureStage < 0 || TextureStage >= NDrawShader::NumTextureStages )
	{
		return false;
	}
	const auto& Selected = Data->Levels[Level]; // ここで選んだ段の容量と必要なシェーダーだけを検査する。
	const bool bWholeLevel = SectionIndex == INDEX_NONE; // 全範囲の一括記録では、材質ごとの半透明順を保証できない。
	if ( bWholeLevel ? Selected.bHasTranslucent : !Selected.Sections.IsValidIndex( SectionIndex ) )
	{
		return false;
	}
	const bool bNeedsMask = bWholeLevel ? Selected.bHasMask : Selected.Sections[SectionIndex].OpacityCutoff >= 0.0f; // 半透明材質は通常の画素シェーダーで合成する。
	const int64 NumWords = bWholeLevel ? Selected.NumWords : Selected.Sections[SectionIndex].NumWords + TextureWords; // 単独で描く範囲にも末尾の画像解除が必要。
	return ( !bNeedsMask || ( MaskedPixel.IsValid() && MaskedPixel.Stage == EShaderStage::Pixel ) ) && UsedWords <= TNumericLimits<int32>::Max() - NumWords;
}

bool FStaticModelPassMesh::Record( FDrawContext& Draw, FShaderHandle SolidPixel, FShaderHandle TexturedPixel, int32 TextureStage, int32 Level, FShaderHandle MaskedPixel ) const
{
	if ( !CanRecord( Draw.GetNumWords(), SolidPixel, TexturedPixel, TextureStage, Level, MaskedPixel, INDEX_NONE ) )
	{
		return false;
	}
	RecordChecked( Draw, SolidPixel, TexturedPixel, TextureStage, Level, MaskedPixel, INDEX_NONE );
	return true;
}

void FStaticModelPassMesh::RecordChecked( FDrawContext& Draw, FShaderHandle SolidPixel, FShaderHandle TexturedPixel, int32 TextureStage, int32 Level, FShaderHandle MaskedPixel, int32 SectionIndex ) const
{
	const auto& Sections = Data->Levels[Level].Sections; // 半透明材質を単独で渡すときも、元の段の形状を共有する。
	const int32 First = SectionIndex == INDEX_NONE ? 0 : SectionIndex; // 記録する最初の範囲。
	const int32 End = SectionIndex == INDEX_NONE ? Sections.Num() : First + 1; // 記録する範囲の終端。
	for ( int32 Index = First; Index < End; ++Index )
	{
		const auto& Section = Sections[Index]; // この材質の画像と形状をひとまとまりに書く。
		if ( Section.Texture.IsValid() )
		{
			Draw.ShaderTexture( TextureStage, Section.Texture );
		}
		else
		{
			Draw.StopUsingShaderTexture( TextureStage );
		}
		if ( Section.OpacityCutoff >= 0.0f )
		{
			const FVector4 Mask( Section.OpacityCutoff, Section.Texture.IsValid() ? 1.0f : 0.0f, 0.0f, 0.0f ); // StaticModelInterface.hlsli の b12。範囲ごとの値を命令へ複写する。
			Draw.ShaderConstants( EShaderStage::Pixel, 12, Mask );
			Draw.UsePixelShader( MaskedPixel );
		}
		else
		{
			Draw.UsePixelShader( Section.Texture.IsValid() ? TexturedPixel : SolidPixel );
		}
		for ( const FShaderMeshSnapshot& Mesh : Section.Meshes )
		{
			Draw.PrimitiveShader3D( Mesh );
		}
	}
	Draw.StopUsingShaderTexture( TextureStage );
}
