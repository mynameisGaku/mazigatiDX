// SPDX-License-Identifier: MIT
#include "FbxImporter.h"
#include "PmxImporter.h"

#include <cstdint>

#include "VendorModules/ufbx/ufbx.h"

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/Map.h"
#include "Library/Core/Types/Numeric.h"

namespace
{
	FImportMatrix ToImportMatrix( const ufbx_matrix& Source )
	{
		// ufbx は列ベクトル（列が基底ベクトル・4 列目が移動）。DirectX は行ベクトル（行が基底ベクトル・4 行目が移動）なので、そのまま転置になる
		FImportMatrix Result;
		for ( int32 Column = 0; Column < 4; ++Column )
		{
			Result.M[Column * 4 + 0] = static_cast<float32>( Source.cols[Column].x );
			Result.M[Column * 4 + 1] = static_cast<float32>( Source.cols[Column].y );
			Result.M[Column * 4 + 2] = static_cast<float32>( Source.cols[Column].z );
			Result.M[Column * 4 + 3] = Column == 3 ? 1.0f : 0.0f;
		}
		return Result;
	}

	FString ToFString( const ufbx_string& Text )
	{
		return Text.data != nullptr && Text.length > 0 ? FString( Text.data, static_cast<int32>( Text.length ) ) : FString();
	}

	// 材質に指定された切り抜き境界を読む。型や個数が異なる値と、0～1の外の値は受け付けない。
	bool ReadOpacityCutoff( const ufbx_prop& Property, ufbx_file_format Format, float32& OutCutoff )
	{
		float64 Value = Property.value_real; // 範囲を確認してから描画用の精度へ変換する。
		if ( Format == UFBX_FILE_FORMAT_OBJ || Format == UFBX_FILE_FORMAT_MTL )
		{
			// MTLの任意属性は文字列としても残る。余分な引数や数値以外の文字を検出する。
			const TOptional<float64> Parsed = ToFString( Property.value_str ).TryParseFloat();
			if ( !Parsed.IsSet() )
			{
				return false;
			}
			Value = Parsed.GetValue();
		}
		else if ( ( Property.type != UFBX_PROP_NUMBER && Property.type != UFBX_PROP_INTEGER ) || !( Property.flags & UFBX_PROP_FLAG_VALUE_REAL ) )
		{
			return false;
		}
		if ( !NMath::IsFinite( Value ) || Value < 0.0 || Value > 1.0 )
		{
			return false;
		}
		OutCutoff = static_cast<float32>( Value );
		return true;
	}

	// ディレクトリ部分を除いたファイル名
	FString GetFileNameOnly( const FString& Path )
	{
		const int32 Separator = NMath::Max( Path.FindLast( "/" ), Path.FindLast( "\\" ) );
		return Separator == INDEX_NONE ? Path : Path.Mid( Separator + 1 );
	}

	struct FCornerKey
	{
		uint32_t Position;
		uint32_t Normal;
		uint32_t UV;
		bool operator==( const FCornerKey& Other ) const { return Position == Other.Position && Normal == Other.Normal && UV == Other.UV; }
		// TMap のキーにするためのハッシュ（位置・法線・UV の番号を混ぜる）。
		friend uint32 GetTypeHash( const FCornerKey& Key ) { return HashCombine( HashCombine( GetTypeHash( Key.Position ), GetTypeHash( Key.Normal ) ), GetTypeHash( Key.UV ) ); }
	};

	// 全ノードを採取しても行列の合計が64 MiBを超えないよう、取り込み前に仕事量を検査する。
	bool CheckAnimationSampling( const ufbx_scene& Scene, float32 RequestedFps, FString& OutError )
	{
		static constexpr uint64 MaxSampleMatrices = 1048576; // 16要素のfloat行列を最大64 MiB分まで採取する。
		const float64 Fps = static_cast<float64>( NMath::Max( RequestedFps, 1.0f ) ); // 従来の1 fps未満の扱いを保つ。
		uint64 Nodes = 0; // 実際にサンプリングするルート以外のノード数。
		for ( size_t Index = 0; Index < Scene.nodes.count; ++Index )
		{
			if ( !Scene.nodes.data[Index]->is_root )
			{
				++Nodes;
			}
		}
		uint64 Remaining = MaxSampleMatrices; // 全クリップを合計した残りの採取回数。
		for ( size_t Index = 0; Index < Scene.anim_stacks.count; ++Index )
		{
			const ufbx_anim_stack* Stack = Scene.anim_stacks.data[Index]; // 採取する時間範囲。
			if ( !NMath::IsFinite( Stack->time_begin ) || !NMath::IsFinite( Stack->time_end ) )
			{
				OutError = "Animation has a non-finite time range";
				return false;
			}
			if ( !( Stack->time_end > Stack->time_begin ) || !Stack->anim )
			{
				continue;
			}
			const float64 Samples = NMath::Max( NMath::Floor( ( Stack->time_end - Stack->time_begin ) * Fps + 0.5 ) + 1.0, 2.0 ); // 整数変換より先に上限と桁あふれを確認する。
			if ( !NMath::IsFinite( Samples ) || Samples > static_cast<float64>( TNumericLimits<int32>::Max() ) || Samples > static_cast<float64>( MaxSampleMatrices ) )
			{
				OutError = "Animation sampling exceeds the limit";
				return false;
			}
			const uint64 Count = static_cast<uint64>( Samples ); // 検査済みのキー数。
			if ( Nodes != 0 && Count > Remaining / Nodes )
			{
				OutError = "Animation sampling exceeds the limit";
				return false;
			}
			Remaining -= Count * Nodes;
		}
		return true;
	}

	class FSceneBuilder
	{
	public:
		FSceneBuilder( const ufbx_scene& InSource, const FImportOptions& InOptions, FImportedScene& InOut )
			: Source( InSource )
			, Options( InOptions )
			, Out( InOut )
		{
		}

		// 場面を組み立てる。材質の指定が不正なら理由を返す。
		bool Build( FString& OutError )
		{
			if ( !BuildMaterials( OutError ) )
			{
				return false;
			}
			BuildNodes();
			BuildMeshes();
			if ( Options.bImportAnimations )
			{
				BuildAnimations();
			}
			return true;
		}

	private:
		int32 GetNodeIndex( const ufbx_node* Node ) const { return Node != nullptr && Node->typed_id < static_cast<size_t>( NodeMap.Num() ) ? NodeMap[static_cast<int32>( Node->typed_id )] : -1; }

		void BuildNodes()
		{
			NodeMap.Init( -1, static_cast<int32>( Source.nodes.count ) );
			for ( size_t i = 0; i < Source.nodes.count; ++i )
			{
				const ufbx_node* Node = Source.nodes.data[i];
				if ( Node->is_root )
				{
					continue;   // ルートは変換を持たない（空の入れ物）
				}
				NodeMap[static_cast<int32>( i )] = Out.Nodes.Num();
				FImportedNode Imported;
				Imported.Name = ToFString( Node->name );
				Imported.Local = ToImportMatrix( Node->node_to_parent );
				Out.Nodes.Add( Imported );
			}
			for ( size_t i = 0; i < Source.nodes.count; ++i )
			{
				const ufbx_node* Node = Source.nodes.data[i];
				if ( NodeMap[static_cast<int32>( i )] < 0 )
				{
					continue;
				}
				Out.Nodes[NodeMap[static_cast<int32>( i )]].Parent = Node->parent != nullptr && !Node->parent->is_root ? GetNodeIndex( Node->parent ) : -1;
			}
		}

		int32 AddTexture( const ufbx_texture* Texture )
		{
			if ( Texture == nullptr )
			{
				return -1;
			}
			// 重ね合わせなどの合成テクスチャは、中の最初のファイルを使う
			if ( Texture->type != UFBX_TEXTURE_FILE && Texture->file_textures.count > 0 )
			{
				Texture = Texture->file_textures.data[0];
			}
			if ( Texture->type != UFBX_TEXTURE_FILE )
			{
				return -1;
			}

			if ( const int32* Found = TextureMap.Find( Texture->typed_id ) )
			{
				return *Found;
			}

			FImportedTexture Imported;
			FString File = ToFString( Texture->relative_filename );
			if ( File.IsEmpty() )
			{
				File = ToFString( Texture->filename );
			}
			if ( File.IsEmpty() )
			{
				File = ToFString( Texture->absolute_filename );
			}
			if ( Texture->content.size > 0 )
			{
				const uint8* Bytes = static_cast<const uint8*>( Texture->content.data );
				Imported.EmbeddedData = TArray<uint8>( Bytes, static_cast<int32>( Texture->content.size ) );
				File = GetFileNameOnly( File );   // 埋め込みは、フォルダを付けずファイル名にする
				if ( File.IsEmpty() )
				{
					File = FString::Printf( "texture%d.png", Out.Textures.Num() );
				}
			}
			if ( File.IsEmpty() )
			{
				return -1;
			}
			Imported.File = File;
			const int32 Index = Out.Textures.Add( Imported );
			TextureMap.Add( Texture->typed_id, Index );
			return Index;
		}

		// 元材質ごとの色・画像・描画指定を写し、不正な指定があれば材質名を返す。
		bool BuildMaterials( FString& OutError )
		{
			for ( size_t i = 0; i < Source.materials.count; ++i )
			{
				const ufbx_material* Material = Source.materials.data[i];
				FImportedMaterial Imported;
				Imported.Name = ToFString( Material->name );
				const ufbx_prop* Cutoff = ufbx_find_prop( &Material->props, "GXOpacityCutoff" ); // 作者が明示した材質だけを切り抜く。
				if ( Cutoff && !ReadOpacityCutoff( *Cutoff, Source.metadata.file_format, Imported.OpacityCutoff ) )
				{
					OutError = FString::Printf( "Material '%s': GXOpacityCutoff must be a number between 0 and 1", *Imported.Name );
					return false;
				}
				if ( const ufbx_prop* Blend = ufbx_find_prop( &Material->props, "GXSurfaceBlend" ) )
				{
					const bool bMtl = Source.metadata.file_format == UFBX_FILE_FORMAT_OBJ || Source.metadata.file_format == UFBX_FILE_FORMAT_MTL; // MTLの拡張属性は型がなく、行の引数全体が文字列に入る。
					if ( ( !bMtl && Blend->type != UFBX_PROP_STRING ) || ToFString( Blend->value_str ) != "Translucent" )
					{
						OutError = FString::Printf( "Material '%s': GXSurfaceBlend must be the string Translucent", *Imported.Name );
						return false;
					}
					if ( Cutoff )
					{
						OutError = FString::Printf( "Material '%s': GXSurfaceBlend Translucent conflicts with GXOpacityCutoff", *Imported.Name );
						return false;
					}
					Imported.bTranslucent = true;
				}
				Imported.bDoubleSided = Material->features.double_sided.enabled; // FBXが明示する両面描画の設定。

				const ufbx_material_map& Base = Material->pbr.base_color.has_value || Material->pbr.base_color.texture != nullptr ? Material->pbr.base_color : Material->fbx.diffuse_color;
				if ( Base.has_value )
				{
					Imported.Diffuse[0] = static_cast<float32>( Base.value_vec4.x );
					Imported.Diffuse[1] = static_cast<float32>( Base.value_vec4.y );
					Imported.Diffuse[2] = static_cast<float32>( Base.value_vec4.z );
					Imported.Diffuse[3] = 1.0f;
				}
				if ( Material->pbr.opacity.has_value )
				{
					Imported.Diffuse[3] = NMath::Clamp( static_cast<float32>( Material->pbr.opacity.value_real ), 0.0f, 1.0f );
				}
				else if ( Material->fbx.transparency_factor.has_value )
				{
					Imported.Diffuse[3] = NMath::Clamp( 1.0f - static_cast<float32>( Material->fbx.transparency_factor.value_real ), 0.0f, 1.0f );
				}
				Imported.Texture = AddTexture( Base.texture );

				if ( Material->fbx.specular_color.has_value )
				{
					const float32 Factor = Material->fbx.specular_factor.has_value ? static_cast<float32>( Material->fbx.specular_factor.value_real ) : 1.0f;
					Imported.Specular[0] = static_cast<float32>( Material->fbx.specular_color.value_vec3.x ) * Factor;
					Imported.Specular[1] = static_cast<float32>( Material->fbx.specular_color.value_vec3.y ) * Factor;
					Imported.Specular[2] = static_cast<float32>( Material->fbx.specular_color.value_vec3.z ) * Factor;
				}
				if ( Material->fbx.specular_exponent.has_value )
				{
					Imported.Power = static_cast<float32>( Material->fbx.specular_exponent.value_real );
				}
				if ( Material->fbx.emission_color.has_value )
				{
					const float32 Factor = Material->fbx.emission_factor.has_value ? static_cast<float32>( Material->fbx.emission_factor.value_real ) : 1.0f;
					Imported.Emissive[0] = static_cast<float32>( Material->fbx.emission_color.value_vec3.x ) * Factor;
					Imported.Emissive[1] = static_cast<float32>( Material->fbx.emission_color.value_vec3.y ) * Factor;
					Imported.Emissive[2] = static_cast<float32>( Material->fbx.emission_color.value_vec3.z ) * Factor;
				}
				Out.Materials.Add( Imported );
			}
			return true;
		}

		void BuildMeshes()
		{
			for ( size_t NodeIndex = 0; NodeIndex < Source.nodes.count; ++NodeIndex )
			{
				const ufbx_node* Node = Source.nodes.data[NodeIndex];
				if ( Node->mesh == nullptr || NodeMap[static_cast<int32>( NodeIndex )] < 0 )
				{
					continue;
				}
				BuildMesh( *Node, *Node->mesh, NodeMap[static_cast<int32>( NodeIndex )] );
			}
		}

		void BuildMesh( const ufbx_node& Node, const ufbx_mesh& Mesh, int32 ImportedNode )
		{
			if ( Mesh.num_triangles == 0 || !Mesh.vertex_position.exists )
			{
				return;
			}

			FImportedMesh Imported;
			Imported.Name = ToFString( Node.name );
			Imported.Node = ImportedNode;
			Imported.bHasBlendShapes = Mesh.blend_deformers.count > 0;
			Imported.bHasVertexCache = Mesh.cache_deformers.count > 0;

			const ufbx_skin_deformer* Skin = Mesh.skin_deformers.count > 0 ? Mesh.skin_deformers.data[0] : nullptr;
			Imported.bHasUnsupportedSkinning = Mesh.skin_deformers.count > 1 || ( Skin != nullptr && Skin->skinning_method != UFBX_SKINNING_METHOD_LINEAR && Skin->skinning_method != UFBX_SKINNING_METHOD_RIGID );
			const bool bHasUV = Mesh.vertex_uv.exists;
			const bool bHasNormal = Mesh.vertex_normal.exists;

			// 頂点ごとの骨の影響（元の頂点の番号ごと。多すぎる分は切って、合計を 1 にしてある）
			TArray<TArray<FImportInfluence>> Influences;
			if ( Skin != nullptr )
			{
				Influences.SetNum( static_cast<int32>( Mesh.num_vertices ) );
				for ( size_t Vertex = 0; Vertex < Mesh.num_vertices && Vertex < Skin->vertices.count; ++Vertex )
				{
					const ufbx_skin_vertex& SkinVertex = Skin->vertices.data[Vertex];
					int64 NumPositiveInfluences = 0; // 切り捨て前の正の影響数。
					for ( uint32_t k = 0; k < SkinVertex.num_weights; ++k )
					{
						const ufbx_skin_weight& Weight = Skin->weights.data[SkinVertex.weight_begin + k];
						const float32 ImportedWeight = static_cast<float32>( Weight.weight ); // 中間形式で保持する重み。
						if ( Weight.weight > 0.0 )
						{
							++NumPositiveInfluences;
						}
						if ( !NMath::IsFinite( ImportedWeight ) )
						{
							Imported.bHasUnsupportedSkinning = true;
							continue;
						}
						Influences[static_cast<int32>( Vertex )].Add( FImportInfluence { static_cast<int32>( Weight.cluster_index ), ImportedWeight } );
					}
					NImportedScene::LimitInfluences( Influences[static_cast<int32>( Vertex )], Options.MaxSkinInfluences == 0 ? TNumericLimits<int32>::Max() : Options.MaxSkinInfluences );
					// 正規化後にfloat32で0になった影響も欠落として数える。
					Influences[static_cast<int32>( Vertex )].RemoveAll( []( const FImportInfluence& Influence ) { return !( Influence.Weight > 0.0f ); } );
					Imported.NumDiscardedSkinInfluences += NumPositiveInfluences - Influences[static_cast<int32>( Vertex )].Num();
				}
			}

			TMap<FCornerKey, int32> VertexMap;   // 出力の頂点の番号（元の頂点の組ごと）
			TArray<uint32_t> ControlPoints;   // 出力の頂点ごとの、元の頂点の番号
			TArray<uint32_t> Triangles;
			Triangles.SetNum( static_cast<int32>( NMath::Max<size_t>( Mesh.max_face_triangles * 3, 3 ) ) );

			for ( size_t FaceIndex = 0; FaceIndex < Mesh.faces.count; ++FaceIndex )
			{
				const ufbx_face Face = Mesh.faces.data[FaceIndex];
				if ( Face.num_indices < 3 )
				{
					continue;
				}
				const uint32_t NumTriangles = ufbx_triangulate_face( Triangles.GetData(), Triangles.Num(), &Mesh, Face );

				int32 Material = -1;
				if ( Mesh.face_material.count > FaceIndex )
				{
					const uint32_t Slot = Mesh.face_material.data[FaceIndex];
					const ufbx_material* Used = nullptr;
					if ( Node.materials.count > Slot )
					{
						Used = Node.materials.data[Slot];
					}
					else if ( Mesh.materials.count > Slot )
					{
						Used = Mesh.materials.data[Slot];
					}
					if ( Used != nullptr )
					{
						Material = static_cast<int32>( Used->typed_id );
					}
				}

				for ( uint32_t Triangle = 0; Triangle < NumTriangles; ++Triangle )
				{
					for ( int32 Corner = 0; Corner < 3; ++Corner )
					{
						const uint32_t Index = Triangles[Triangle * 3 + Corner];
						const FCornerKey Key { Mesh.vertex_position.indices.data[Index], bHasNormal ? Mesh.vertex_normal.indices.data[Index] : 0u, bHasUV ? Mesh.vertex_uv.indices.data[Index] : 0u };
						int32 VertexIndex = INDEX_NONE;
						if ( const int32* Found = VertexMap.Find( Key ) )
						{
							VertexIndex = *Found;
						}
						else
						{
							const ufbx_vec3 Position = Mesh.vertex_position.values.data[Key.Position];
							Imported.Positions.Add( FVector3( static_cast<float32>( Position.x ), static_cast<float32>( Position.y ), static_cast<float32>( Position.z ) ) );
							if ( bHasNormal )
							{
								const ufbx_vec3 Normal = Mesh.vertex_normal.values.data[Key.Normal];
								Imported.Normals.Add( FVector3( static_cast<float32>( Normal.x ), static_cast<float32>( Normal.y ), static_cast<float32>( Normal.z ) ) );
							}
							else
							{
								Imported.Normals.Add( FVector3( 0.0f, 1.0f, 0.0f ) );
							}
							if ( bHasUV )
							{
								const ufbx_vec2 UV = Mesh.vertex_uv.values.data[Key.UV];
								Imported.UVs.Add( FVector2( static_cast<float32>( UV.x ), 1.0f - static_cast<float32>( UV.y ) ) );   // FBX は下が 0、DirectX は上が 0
							}
							ControlPoints.Add( Mesh.vertex_indices.data[Index] );
							VertexIndex = Imported.Positions.Num() - 1;
							VertexMap.Add( Key, VertexIndex );
						}
						Imported.Indices.Add( VertexIndex );
					}
					Imported.TriangleMaterials.Add( Material );
				}
			}
			if ( Imported.Indices.IsEmpty() )
			{
				return;
			}

			if ( Skin != nullptr )
			{
				for ( size_t ClusterIndex = 0; ClusterIndex < Skin->clusters.count; ++ClusterIndex )
				{
					const ufbx_skin_cluster* Cluster = Skin->clusters.data[ClusterIndex];
					FImportedCluster Imported_Cluster;
					Imported_Cluster.BoneNode = GetNodeIndex( Cluster->bone_node );
					Imported_Cluster.Offset = ToImportMatrix( Cluster->geometry_to_bone );
					Imported.Clusters.Add( Imported_Cluster );
				}
				for ( int32 Vertex = 0; Vertex < Imported.Positions.Num(); ++Vertex )
				{
					for ( const FImportInfluence& Influence : Influences[ControlPoints[Vertex]] )
					{
						if ( !Imported.Clusters.IsValidIndex( Influence.Cluster ) )
						{
							Imported.bHasUnsupportedSkinning = true;
							continue;
						}
						Imported.Clusters[Influence.Cluster].Vertices.Add( Vertex );
						Imported.Clusters[Influence.Cluster].Weights.Add( Influence.Weight );
					}
				}
				for ( const FImportedCluster& Cluster : Imported.Clusters )
				{
					if ( Cluster.BoneNode < 0 && !Cluster.Vertices.IsEmpty() )
					{
						Imported.bHasUnsupportedSkinning = true;
					}
				}
				// 骨が見つからなかった・頂点が 1 つもないクラスターは捨てる
				Imported.Clusters.RemoveAll( []( const FImportedCluster& Cluster ) { return Cluster.BoneNode < 0 || Cluster.Vertices.IsEmpty(); } );
			}
			Out.Meshes.Add( Imported );
		}

		void BuildAnimations()
		{
			const double Fps = static_cast<double>( NMath::Max( Options.AnimFps, 1.0f ) );
			for ( size_t StackIndex = 0; StackIndex < Source.anim_stacks.count; ++StackIndex )
			{
				const ufbx_anim_stack* Stack = Source.anim_stacks.data[StackIndex];
				const double Begin = Stack->time_begin, End = Stack->time_end;
				if ( !( End > Begin ) || Stack->anim == nullptr )
				{
					continue;
				}

				FImportedAnimation Animation;
				Animation.Name = ToFString( Stack->name );
				Animation.Fps = static_cast<float32>( Fps );
				Animation.NumKeys = NMath::Max( static_cast<int32>( NMath::Floor( ( End - Begin ) * Fps + 0.5 ) ) + 1, 2 );

				for ( size_t NodeIndex = 0; NodeIndex < Source.nodes.count; ++NodeIndex )
				{
					const ufbx_node* Node = Source.nodes.data[NodeIndex];
					const int32 Imported = NodeMap[static_cast<int32>( NodeIndex )];
					if ( Imported < 0 )
					{
						continue;
					}

					FImportedTrack Track;
					Track.Node = Imported;
					bool bAnimated = false;
					for ( int32 Key = 0; Key < Animation.NumKeys; ++Key )
					{
						const double Time = NMath::Min( Begin + static_cast<double>( Key ) / Fps, End );
						const ufbx_transform Transform = ufbx_evaluate_transform( Stack->anim, Node, Time );
						const ufbx_matrix Matrix = ufbx_transform_to_matrix( &Transform );
						Track.Keys.Add( ToImportMatrix( Matrix ) );
						if ( !Track.Keys.Last().NearlyEquals( Out.Nodes[Imported].Local, 1.0e-5f ) )
						{
							bAnimated = true;
						}
					}
					if ( bAnimated )
					{
						Animation.Tracks.Add( Track );
					}
				}
				Out.Animations.Add( Animation );
			}
		}

		const ufbx_scene& Source;
		const FImportOptions& Options;
		FImportedScene& Out;
		TArray<int32> NodeMap;                 // ufbx のノードの番号 -> FImportedScene::Nodes の番号（ルートは -1）
		TMap<uint32, int32> TextureMap;
	};
}

bool NModelImport::ImportFromMemory( const void* Data, usize Size, const FString& FileName, const FImportOptions& Options, FImportedScene& OutScene, FString& OutError )
{
	OutScene = FImportedScene();
	OutError.Empty();
	if ( Data == nullptr || Size == 0 )
	{
		OutError = "the file is empty";
		return false;
	}
	if ( FileName.EndsWith( ".pmx", ESearchCase::IgnoreCase ) ) // PMX は、FBX / OBJ と違う形式（ufbx は読めない）。
	{
		return ImportPmx( Data, Size, Options, OutScene, OutError );
	}

	if ( Options.bImportAnimations && !NMath::IsFinite( Options.AnimFps ) )
	{
		OutError = "AnimFps must be finite";
		return false;
	}

	if ( Options.MaxSkinInfluences < 0 )
	{
		OutError = "MaxSkinInfluences must be zero or greater";
		return false;
	}

	ufbx_load_opts LoadOptions = {};
	if ( Options.bRequireStatic )
	{
		LoadOptions.temp_allocator.memory_limit = 256 * 1024 * 1024;
		LoadOptions.result_allocator.memory_limit = 256 * 1024 * 1024;
	}
	// Y が上の右手系に回す（FBX の上の軸が Z の場合など）。単位は変えない
	LoadOptions.target_axes = ufbx_axes_right_handed_y_up;
	LoadOptions.space_conversion = UFBX_SPACE_CONVERSION_ADJUST_TRANSFORMS;
	// 単純な「移動・回転・拡大だけ」の階層にする
	LoadOptions.geometry_transform_handling = UFBX_GEOMETRY_TRANSFORM_HANDLING_HELPER_NODES;
	LoadOptions.inherit_mode_handling = UFBX_INHERIT_MODE_HANDLING_COMPENSATE;
	LoadOptions.pivot_handling = UFBX_PIVOT_HANDLING_ADJUST_TO_ROTATION_PIVOT;
	LoadOptions.generate_missing_normals = true;
	// OBJ が参照する .mtl を読む（無くても失敗にしない）
	LoadOptions.load_external_files = true;
	LoadOptions.ignore_missing_external_files = !Options.bRequireStatic; // 静的取り込みではMTL欠落も失敗にする。
	LoadOptions.filename.data = *FileName;
	LoadOptions.filename.length = SIZE_MAX;

	ufbx_error Error;
	ufbx_scene* Scene = ufbx_load_memory( Data, Size, &LoadOptions, &Error );
	if ( Scene == nullptr )
	{
		char Buffer[512];
		ufbx_format_error( Buffer, sizeof( Buffer ), &Error );
		OutError = Buffer;
		return false;
	}

	if ( Options.bRequireStatic && ( Scene->skin_deformers.count > 0 || Scene->blend_deformers.count > 0 || Scene->cache_deformers.count > 0 || Scene->anim_curves.count > 0 ) )
	{
		OutError = "Static import does not support skinning, morphs, vertex caches or animation curves";
		ufbx_free_scene( Scene );
		return false;
	}
	if ( Options.bImportAnimations && !CheckAnimationSampling( *Scene, Options.AnimFps, OutError ) )
	{
		ufbx_free_scene( Scene );
		return false;
	}
	FImportedScene Imported; // 読み込みがすべて成功してから呼び出し側に渡す。
	FSceneBuilder Builder( *Scene, Options, Imported );
	const bool bBuilt = Builder.Build( OutError ); // 材質の指定を含む組み立て結果。
	ufbx_free_scene( Scene );
	if ( bBuilt )
	{
		OutScene = MoveTemp( Imported );
	}
	return bBuilt;
}
