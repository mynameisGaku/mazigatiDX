// SPDX-License-Identifier: MIT
#include "ModelSceneCommands.h"
#include "ModelSceneSurfaceDraw.h"
#include "Library/Core/Collection/Map.h"
#include "Library/Core/Collection/String.h"
#include "Library/Core/Interfaces/Render/IStaticModelSource.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/Asset/Model/Model.h"
#include "Library/Framework/Material/Material.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Draw/DrawCommand.h"
#include "Library/Framework/Render/Mesh/ModelPoseSnapshot.h"
#include "Library/Framework/Render/Mesh/StaticModelPassMesh.h"
#include "Library/Framework/Render/Scene/DrawSceneKeyData.h"
#include "Library/Framework/Render/State/Lighting.h"

// ひとまとまりのモデル記録に必要な不変データ。ゲームの可変な個体を後から参照しない。
struct FModelSceneCommandsData
{
	struct FInstance
	{
		FStaticModelPassMesh Mesh; // 同じ形状の個体が共有する準備済みデータ。
		FMatrix4x4 World; // この描画が指定したワールド変換。
		float32 Opacity; // 全材質に一度掛ける個体の不透明度。
		int32 Level; // 取り込み時のカメラで選んだ詳細度。材質番号はこの段を参照する。
		bool bListed = false; // 半透明の個体一覧へ最初の一範囲だけを加えるための印。
	};
	FCamera Camera; // 描画中に共通の視点。
	FCameraViewport Viewport; // 射影を合わせる描画先の寸法。
	TArray<FLight> Lights; // 全描画に共通する光。通常描画の6灯制限は使わない。
	FColor Ambient = FColor::Black; // 全体の環境光。
	TArray<FInstance> Instances; // 命令順の個体。
	TArray<FModelSceneDrawRange> OpaqueRanges; // 入力順で先に深度を書く範囲。
	TArray<FModelSceneDrawRange> TranslucentRanges; // 完全透明を除いた合成範囲。全入力を受け取ってから遠い順に並べる。
	TArray<FModelSceneSurfaceDraw> BoundSurfaces; // 通常パスから外した範囲だけを所有する。
	TArray<int32> TranslucentOrder; // 半透明の範囲が登場する順に、元の個体番号を一度ずつ保持する。
	TMap<const FDrawVertex3D*, FStaticModelPassMesh> ByGeometry; // この版で使う不変形状だけを次の取り込みで再利用する。
	const IStaticModelSource* ModelSource = nullptr; // モデル番号を発行した登録元の同一性。
	const ITextureDrawSource* TextureSource = nullptr; // 材質の画像を登録した窓口の同一性。
};

namespace
{
	// 理由を要求されたときだけ書き込み、変更前のシーンを維持する。
	bool Reject( FString* Out, const char* Reason )
	{
		if ( Out )
		{
			*Out = Reason;
		}
		return false;
	}

	// 状態命令の値の個数を返す。既定状態を変えうる未知の命令は省かず拒否する。
	int32 PayloadWords( EDrawCommand Type )
	{
		switch ( Type )
		{
		case EDrawCommand::Model3D: return sizeof( FDrawModelData ) / 4;
		case EDrawCommand::BeginScene3D:
		case EDrawCommand::EndScene3D: return 0;
		case EDrawCommand::SceneDrawKey3D: return sizeof( FDrawSceneKeyData ) / 4;
		case EDrawCommand::PushLight: return sizeof( FDrawLightData ) / 4;
		case EDrawCommand::PopLight: return sizeof( FDrawPopLightData ) / 4;
		case EDrawCommand::DefaultLight: return sizeof( FDrawDefaultLightData ) / 4;
		case EDrawCommand::AmbientLight: return sizeof( FDrawAmbientLightData ) / 4;
		case EDrawCommand::UseLighting: return sizeof( FDrawUseLightingData ) / 4;
		case EDrawCommand::PushCamera: return sizeof( FDrawCameraData ) / 4;
		case EDrawCommand::PopCamera: return sizeof( FDrawPopCameraData ) / 4;
		default: return -1;
		}
	}

	// 通常命令から三次元の座標または方向を取り出す。
	FVector3 ToVector( const float32 ( &V )[3] )
	{
		return FVector3( V[0], V[1], V[2] );
	}

	// 命令が保持するRGBを、点灯時の色へ戻す。
	FColor ToColor( const float32 ( &V )[3] )
	{
		return FColor( V[0], V[1], V[2] );
	}

	// 記録した照明の全項目をゲームのライト型に戻す。
	FLight ReadLight( const FDrawLightData& Data )
	{
		FLight Light; // 減衰・到達範囲・色を含め元の描画命令と同じ光。
		Light.Type = static_cast<EDrawLightType>( Data.Type );
		Light.Position = ToVector( Data.Position );
		Light.Direction = ToVector( Data.Direction );
		Light.Diffuse = ToColor( Data.Diffuse );
		Light.Specular = ToColor( Data.Specular );
		Light.Ambient = ToColor( Data.Ambient );
		Light.Range = Data.Range;
		Light.ConstantAttenuation = Data.ConstantAttenuation;
		Light.LinearAttenuation = Data.LinearAttenuation;
		Light.QuadraticAttenuation = Data.QuadraticAttenuation;
		Light.OuterAngle = Data.OuterAngle;
		Light.InnerAngle = Data.InnerAngle;
		Light.ShadowMapSlots = Data.ShadowMapSlots;
		return Light;
	}

	// 通常のPushCameraが明示ビューと同じ透視カメラを設定するかを返す。
	bool MatchesCamera( const FDrawCameraData& Data, const FCamera& Camera )
	{
		return Data.Orthographic == 0 && ToVector( Data.Position ) == Camera.Position && ToVector( Data.Target ) == Camera.Target && ToVector( Data.Up ) == Camera.Up && Data.FovY == Camera.FovY && Data.Near == Camera.Near && Data.Far == Camera.Far && Data.HorizontalStretch == Camera.HorizontalStretch && Data.ScreenOffsetX == Camera.ScreenOffset.x && Data.ScreenOffsetY == Camera.ScreenOffset.y;
	}

	// 一回の取り込みで、最初に描く個体から最後の個体まで同じ照明を使うかを調べる。
	struct FSceneLightState
	{
		TArray<FDrawLightData> Stack; // その位置で有効な追加光を順に保持する。
		FColor Ambient = FColor::Black; // 既定の環境光は黒。
		int32 DefaultSlots = NDrawShadowMap::AllSlots; // 既定の方向光の影スロット。負の場合は消灯。

		// 有効な全ての追加光と既定光・環境光が同じか調べる。
		bool Matches( const FSceneLightState& Other ) const
		{
			return DefaultSlots == Other.DefaultSlots && Ambient == Other.Ambient && Stack.Num() == Other.Stack.Num() && ( Stack.IsEmpty() || FMemory::Memcmp( Stack.GetData(), Other.Stack.GetData(), static_cast<usize>( Stack.Num() ) * sizeof( FDrawLightData ) ) == 0 );
		}

		// 既定の方向光を先頭に置き、追加した順に全灯を引き渡す。
		void Store( FModelSceneCommandsData& Out ) const
		{
			Out.Ambient = Ambient;
			if ( DefaultSlots >= 0 )
			{
				FLight Default = FLight::MakeDirectional( FVector3( 1.0f, -1.0f, 1.0f ) ); // 通常の3D描画と同じ既定光。
				Default.Ambient = FColor( 0.33f, 0.33f, 0.33f );
				Default.ShadowMapSlots = DefaultSlots;
				Out.Lights.Add( Default );
			}
			for ( const auto& Light : Stack )
			{
				Out.Lights.Add( ReadLight( Light ) );
			}
		}
	};

	// 前回の記録から変更がない形状を共有し、成功した個体だけを新しい一覧へ加える。
	class CModelSceneReader
	{
	public:
		CModelSceneReader( FModelSceneCommandsData& InNext, const FModelSceneCommandsData* InPrevious, IStaticModelSource& InModels, ITextureDrawSource* InTextures )
			: Next( InNext ), Previous( InPrevious ), Models( InModels ), Textures( InTextures ), CameraForward( InNext.Camera.GetForward() ) {}

		// 生存中の個体を引き、同じ段・同じ材質を二重登録していないか調べる。
		bool ReadBindings( TArrayView<const FModelSceneMaterialBinding> Bindings, FString* Out )
		{
			for ( const auto& Binding : Bindings )
			{
				const auto Model = Binding.Model.Pin(); // 記録中に解放された番号を別の個体へ適用しない。
				if ( !Model )
				{
					continue;
				}
				const auto& Surface = Binding.Surface; // 定義済み Surface と、場面画像の要求を確認する。
				FModelSceneSurfaceDraw Draw; // 選択段ごとの配置を作るときに再利用する分類。
				if ( Model->GetHandle() < 0 || Binding.MaterialIndex < 0 || Binding.Level < 0 || !Surface || !Surface->IsValid() || Surface->GetDomain() != EMaterialDomain::Surface || Surface->GetProgram().bCustomHlsl || !Surface->ConfigureModelSceneSurface( Draw ) )
				{
					return Reject( Out, "モデル材質の指定には、有効な個体・材質番号・段と、分類済みの生成 Surface 材質が必要です。" );
				}
				auto& ByModel = BoundMaterials.FindOrAdd( Model->GetHandle() ); // 個体内の段・材質番号の組。
				for ( const auto& Existing : ByModel )
				{
					if ( Existing.Level == Binding.Level && Existing.Index == Binding.MaterialIndex )
					{
						return Reject( Out, "同じ個体の段と材質が二重に指定されています。" );
					}
				}
				ByModel.Add( { Binding.Level, Binding.MaterialIndex, Model, Surface, MoveTemp( Draw ) } );
			}
			return true;
		}

		// 全命令・照明・範囲を検査する。失敗時に作業中の一覧は公開しない。
		bool Read( TArrayView<const FDrawSpan> Spans, const FDrawSpan& ViewState, FString* Out )
		{
			if ( !ReadSpan( ViewState, true, Out ) )
			{
				return false;
			}
			const FSceneLightState SharedLights = CurrentLights; // 各オブジェクトを同じ状態から始める。
			bRestoreLights = false;
			for ( const FDrawSpan& Span : Spans )
			{
				if ( Span.NumWords == 0 )
				{
					continue;
				}
				if ( bRestoreLights )
				{
					CurrentLights = SharedLights;
					bLightsChanged = true;
					bRestoreLights = false;
				}
				bInScene = bEnded = bPendingKey = false;
				SpanFirstInstance = Next.Instances.Num();
				if ( !ReadSpan( Span, false, Out ) )
				{
					return false;
				}
				if ( bInScene || bPendingKey )
				{
					return Reject( Out, "3Dシーンまたは描画キーが閉じていません。" );
				}
			}
			if ( Next.Instances.IsEmpty() )
			{
				return Reject( Out, "固定モデルの描画がありません。" );
			}
			const auto ByDepth = []( const FModelSceneDrawRange& A, const FModelSceneDrawRange& B )
			{
				if ( A.SortDepth != B.SortDepth )
				{
					return A.SortDepth > B.SortDepth;
				}
				if ( A.ModelIndex != B.ModelIndex )
				{
					return A.ModelIndex < B.ModelIndex;
				}
				return A.SectionIndex < B.SectionIndex;
			};
			Next.TranslucentRanges.Sort( ByDepth );
			BoundTranslucent.Sort( ByDepth );
			int32 NextBound = 0; // 同じ深度では、描画と同じく通常のモデル範囲を先にする。
			const auto List = [&]( const FModelSceneDrawRange& Range )
			{
				auto& Instance = Next.Instances[Range.ModelIndex]; // 材質をまたいでも旧来の個体一覧に重複を作らない。
				if ( !Instance.bListed )
				{
					Next.TranslucentOrder.Add( Range.ModelIndex );
					Instance.bListed = true;
				}
			};
			for ( const auto& Range : Next.TranslucentRanges )
			{
				while ( NextBound < BoundTranslucent.Num() && BoundTranslucent[NextBound].SortDepth > Range.SortDepth )
				{
					List( BoundTranslucent[NextBound++] );
				}
				List( Range );
			}
			while ( NextBound < BoundTranslucent.Num() )
			{
				List( BoundTranslucent[NextBound++] );
			}
			FirstLights.Store( Next );
			return true;
		}

	private:
		// 状態だけを受け付ける先頭の範囲、または一つのオブジェクトの独立した命令を読む。
		bool ReadSpan( const FDrawSpan& Commands, bool bViewState, FString* Out )
		{
			if ( Commands.NumWords < 0 || ( Commands.NumWords > 0 && !Commands.Words ) )
			{
				return Reject( Out, "描画命令の範囲が不正です。" );
			}
			for ( int32 Offset = 0; Offset < Commands.NumWords; )
			{
				const uint32 Header = Commands.Words[Offset]; // 複製前に命令の長さを検査する。
				const int32 Count = static_cast<int32>( Header >> 16 ); // ヘッダーを含む語数。
				const EDrawCommand Type = static_cast<EDrawCommand>( Header & 255 ); // 通常描画の命令種別。
				if ( Count < 1 || Count > Commands.NumWords - Offset )
				{
					return Reject( Out, "描画命令の長さが不正です。" );
				}
				const int32 Expected = PayloadWords( Type ); // 未対応の命令と壊れた命令を区別する。
				if ( Expected < 0 )
				{
					if ( Out )
					{
						*Out = FString::Printf( "このモデルシーンは描画命令 %u に対応していません（位置 %d）。", static_cast<uint32>( Type ), Offset );
					}
					return false;
				}
				if ( Expected != Count - 1 || ( Header & 0xff00u ) != 0 )
				{
					return Reject( Out, "描画命令の形式が不正です。" );
				}
				if ( bViewState && ( Type == EDrawCommand::Model3D || Type == EDrawCommand::BeginScene3D || Type == EDrawCommand::EndScene3D || Type == EDrawCommand::SceneDrawKey3D ) )
				{
					return Reject( Out, "ビューの初期状態にはカメラと照明だけを指定してください。" );
				}
				const FDrawCommandView Command{ Type, 0, Commands.Words + Offset + 1, Count - 1 }; // 長さを確認した命令。
				if ( const char* Error = Apply( Command ) )
				{
					return Reject( Out, Error );
				}
				Offset += Count;
			}
			return true;
		}

		// 同じ個体を複数の場所へ描く場合に共有する、一回の取り込み限りの値。
		struct FResolvedModel
		{
			FStaticModelPassMesh Mesh; // 個体の不透明度に依存しない不変形状。
			FVector3 LocalCenter; // 配置前の基準形状の中心。境界がないときは原点。
			float32 Opacity; // 今回この個体の登録から読み取った値。
		};

		// モデルの所有付きビューから個体の不透明度を取り分け、形状・画像が同じ前回の準備結果を使う。
		const FResolvedModel* Resolve( int32 Handle )
		{
			if ( const auto* Existing = ByHandle.Find( Handle ) )
			{
				return Existing;
			}
			const FModelPoseSnapshot Pose = FModelPoseSnapshot::Capture( Models, Handle ); // ゲーム側で個体から参照を切り離す。
			const FStaticModelDrawView* View = Pose.GetView( &Models ); // 既定姿勢を持つ固定モデルだけを受ける。
			if ( !View || !NMath::IsFinite( View->Opacity ) || View->Opacity < 0.0f || View->Opacity > 1.0f )
			{
				return nullptr;
			}
			FStaticModelDrawView Geometry = *View; // 形状の共有相手の不透明度を、この個体に引き継がない。
			Geometry.Opacity = 1.0f;
			const auto* Cached = Next.ByGeometry.Find( View->Vertices ); // 今回の別個体が先に準備した共有形状。
			if ( !Cached && Previous )
			{
				Cached = Previous->ByGeometry.Find( View->Vertices );
			}
			FStaticModelPassMesh Mesh = Cached && Cached->CanReuse( Geometry, Textures ) ? *Cached : FStaticModelPassMesh::Create( Geometry, Textures ); // 各段の材質指定と頂点・画像の不透明度を確かめる。
			if ( !Mesh.IsValid() )
			{
				return nullptr;
			}
			FVector3 LocalCenter = FVector3::Zero; // LODの切り替えに左右されない基準形状の中心。
			if ( View->bHasBounds && View->Opacity > 0.0f && View->Opacity < 1.0f )
			{
				for ( int32 Axis = 0; Axis < 3; ++Axis )
				{
					if ( !NMath::IsFinite( View->BoundsMin[Axis] ) || !NMath::IsFinite( View->BoundsMax[Axis] ) || View->BoundsMin[Axis] > View->BoundsMax[Axis] )
					{
						return nullptr;
					}
					LocalCenter[Axis] = 0.5f * View->BoundsMin[Axis] + 0.5f * View->BoundsMax[Axis];
				}
			}
			Next.ByGeometry.Add( View->Vertices, Mesh );
			return &ByHandle.Add( Handle, FResolvedModel{ MoveTemp( Mesh ), LocalCenter, View->Opacity } );
		}

		// 個体に登録された一段の一つの置換。適用中は元の個体番号も生存させる。
		struct FBoundMaterial
		{
			int32 Level; // 0 は元の形状。
			int32 Index; // 対象段の材質番号。
			TSharedPtr<CModelInstance> Model; // 取り込み中の番号の所有者。
			TSharedPtr<CMaterial> Surface; // 置換先の材質。記録処理にも渡す。
			FModelSceneSurfaceDraw Draw; // 対象となる材質の分類と入力量。
		};

		// 置換した範囲は通常のパスに入れず、既存の特殊材質パスへ渡す。
		bool AddBoundSurface( const FBoundMaterial& Binding, const FResolvedModel& Model, const FMatrix4x4& World, int32 Level, FModelSceneDrawRange Range )
		{
			FModelSceneSurfaceDraw Surface = Binding.Draw; // この範囲の描画と奥行きを追加する。
			Surface.bStandardModel = Surface.Class != ESceneDrawClass::Translucent && Binding.Surface->GetProgram().Shading != EMaterialShading::Substrate;
			if ( Model.Opacity < 1.0f )
			{
				Surface.Class = ESceneDrawClass::Translucent;
			}
			if ( Surface.Class == ESceneDrawClass::Translucent )
			{
				const FVector3 Center = World.TransformPoint( Model.Mesh.GetSectionCenter( Level, Range.SectionIndex ) ); // 選択段の材質範囲の中心。
				Range.SortDepth = bPendingKey ? PendingKey.Depth : FVector3::Dot( Center - Next.Camera.Position, CameraForward );
				if ( !NMath::IsFinite( Range.SortDepth ) )
				{
					return false;
				}
				Surface.SortDepth = Range.SortDepth;
				BoundTranslucent.Add( Range );
			}
			Surface.Record = [Material = Binding.Surface, Mesh = Model.Mesh, World, Level, Section = Range.SectionIndex, Opacity = Model.Opacity]( FDrawContext& Draw, const FModelSceneSurfaceInputs& Inputs )
			{
				return Material->RecordBoundModelSurface( Draw, Inputs, Mesh.GetSectionMeshes( Level, Section ), World, Opacity );
			};
			Next.BoundSurfaces.Add( MoveTemp( Surface ) );
			return true;
		}

		// 選択段の描画範囲を一度ずつ振り分ける。容量・変換後の奥行きが不正な場合は今回の取り込み全体を拒む。
		const char* AddRanges( const FResolvedModel& Model, const FMatrix4x4& World, int32 Level, bool bMaterialBlend, const TArray<FBoundMaterial>* Bindings, bool& bHasTranslucent )
		{
			if ( Model.Opacity == 0.0f )
			{
				return nullptr;
			}
			constexpr int32 MaxRanges = 1024 * 1024; // 多数の共有モデル配置が展開する材質一覧を、ビューあたり約16 MiB以内に保つ。
			const int32 Count = bMaterialBlend ? Model.Mesh.GetNumSections( Level ) : 1; // 既存の不透明・切り抜きだけのモデルはまとめて描く。
			if ( Count > MaxRanges - Next.OpaqueRanges.Num() - Next.TranslucentRanges.Num() - Next.BoundSurfaces.Num() )
			{
				return "ビューの材質描画範囲が上限を超えています。";
			}
			for ( int32 Index = 0; Index < Count; ++Index )
			{
				FModelSceneDrawRange Range{ Next.Instances.Num(), bMaterialBlend ? Index : INDEX_NONE }; // 元の配置と選択段に対応する範囲。
				if ( Bindings )
				{
					const int32 Material = Model.Mesh.GetSectionMaterial( Level, Index ); // 下位段も、その段に登録された材質番号を使う。
					const auto* Binding = Bindings->FindByPredicate( [&]( const FBoundMaterial& Candidate ) { return Candidate.Level == Level && Candidate.Index == Material; } ); // 一つの範囲につき最大一つ。
					if ( Binding )
					{
						if ( !AddBoundSurface( *Binding, Model, World, Level, Range ) )
						{
							return "置換した半透明材質の奥行きが有限ではありません。";
						}
						bHasTranslucent |= Next.BoundSurfaces.Last().Class == ESceneDrawClass::Translucent;
						continue;
					}
				}
				if ( Model.Opacity == 1.0f && ( !bMaterialBlend || !Model.Mesh.IsSectionTranslucent( Level, Index ) ) )
				{
					Next.OpaqueRanges.Add( Range );
					continue;
				}
				const FVector3 Center = bMaterialBlend ? Model.Mesh.GetSectionCenter( Level, Index ) : Model.LocalCenter; // 明示材質は選択範囲、従来の個体フェードは基準形状の中心。
				Range.SortDepth = bPendingKey ? PendingKey.Depth : FVector3::Dot( World.TransformPoint( Center ) - Next.Camera.Position, CameraForward );
				if ( !NMath::IsFinite( Range.SortDepth ) )
				{
					return "半透明範囲の奥行きが有限ではありません。";
				}
				bHasTranslucent = true;
				Next.TranslucentRanges.Add( Range );
			}
			return nullptr;
		}

		// 一つの個体の配置を復元し、全体で共通の照明と一緒に保持する。
		const char* AddModel( const FDrawModelData& Data )
		{
			if ( bEnded )
			{
				return "EndScene3Dの外側にモデルがあります。";
			}
			if ( Data.AnimIndex >= 0 )
			{
				return "描画と同時にアニメーションを変更するモデルには対応していません。";
			}
			if ( Next.Instances.IsEmpty() )
			{
				FirstLights = CurrentLights;
			}
			else if ( bLightsChanged && !FirstLights.Matches( CurrentLights ) )
			{
				return "個体ごとに異なる照明は一つのモデルシーンに収められません。";
			}
			bLightsChanged = false;
			FMatrix4x4 World = FMatrix4x4::Identity; // 通常Modelの4行3列を復元する。
			for ( int32 Index = 0; Index < 12; ++Index )
			{
				if ( !NMath::IsFinite( Data.M[Index] ) )
				{
					return "モデルの配置に有限でない値があります。";
				}
				World.m[Index / 3][Index % 3] = Data.M[Index];
			}
			const FResolvedModel* Model = Resolve( Data.Handle ); // 同一個体の複数配置は準備結果を共有する。
			if ( !Model )
			{
				return "固定モデルを取得できません。所有付きの固定形状、有効な材質・個体不透明度と境界が必要です。";
			}
			const int32 Level = Model->Mesh.SelectLevel( World, Next.Camera ); // この配置の材質範囲と描画の両方に使う詳細度。
			const auto* Bindings = BoundMaterials.Find( Data.Handle ); // 個体が存続する間の、明示的な材質の置換。
			if ( Bindings && !Bindings->ContainsByPredicate( [Level]( const FBoundMaterial& Item ) { return Item.Level == Level; } ) )
			{
				Bindings = nullptr;
			}
			const bool bMaterialBlend = Bindings || Model->Mesh.HasTranslucentSection( Level ); // 置換か半透明がある段だけ、範囲単位に展開する。
			bool bHasTranslucent = Model->Opacity < 1.0f; // 個体と選択された各材質の分類を合わせる。
			if ( const char* Error = AddRanges( *Model, World, Level, bMaterialBlend, Bindings, bHasTranslucent ) )
			{
				return Error;
			}
			const ESceneDrawClass Class = bHasTranslucent ? ESceneDrawClass::Translucent : ESceneDrawClass::Opaque; // キーの深度をどの範囲に渡したか検証する。
			if ( bPendingKey && PendingKey.Class != Class )
			{
				return "3D描画キーの分類が個体の不透明度または選択段の材質と一致しません。";
			}
			Next.Instances.Add( FModelSceneCommandsData::FInstance{ Model->Mesh, World, Model->Opacity, Level } );
			bPendingKey = false;
			return nullptr;
		}

		// 命令を現在の読み取り状態に反映する。対応外の意味を失う場合は理由を返す。
		const char* Apply( const FDrawCommandView& Cmd )
		{
			if ( bPendingKey && Cmd.Type != EDrawCommand::Model3D )
			{
				return "3D描画キーの直後にModelがありません。";
			}
			switch ( Cmd.Type )
			{
			case EDrawCommand::Model3D: return AddModel( Cmd.Read<FDrawModelData>() );
			case EDrawCommand::BeginScene3D:
				if ( bInScene || bEnded || Next.Instances.Num() != SpanFirstInstance )
				{
					return "一つのモデルシーンに複数の範囲や範囲外の個体があります。";
				}
				bInScene = true;
				break;
			case EDrawCommand::EndScene3D:
				if ( !bInScene )
				{
					return "BeginScene3Dがありません。";
				}
				bInScene = false;
				bEnded = true;
				break;
			case EDrawCommand::SceneDrawKey3D:
			{
				PendingKey = Cmd.Read<FDrawSceneKeyData>();
				if ( !bInScene || ( PendingKey.Class != ESceneDrawClass::Opaque && PendingKey.Class != ESceneDrawClass::Translucent ) || !NMath::IsFinite( PendingKey.Depth ) )
				{
					return "シーン内で不透明または半透明の分類と有限な奥行きを指定してください。";
				}
				bPendingKey = true;
				break;
			}
			case EDrawCommand::PushCamera:
				if ( !MatchesCamera( Cmd.Read<FDrawCameraData>(), Next.Camera ) )
				{
					return "一つのモデルシーンでは同じ透視カメラを指定してください。";
				}
				break;
			case EDrawCommand::PopCamera: break; // 積めるカメラは引数と同じ値なので戻り先も等しい。
			case EDrawCommand::UseLighting:
				if ( Cmd.Read<FDrawUseLightingData>().Enabled != 1 )
				{
					return "照明を無効にした描画はこの経路に対応していません。";
				}
				break;
			case EDrawCommand::DefaultLight:
			{
				const auto Default = Cmd.Read<FDrawDefaultLightData>(); // 既定光の点灯と影を受けるスロット。
				if ( ( Default.Enabled != 0 && Default.Enabled != 1 ) || ( Default.ShadowMapSlots & ~NDrawShadowMap::AllSlots ) != 0 )
				{
					return "既定光の設定が不正です。";
				}
				CurrentLights.DefaultSlots = Default.Enabled ? Default.ShadowMapSlots : -1;
				bRestoreLights = bLightsChanged = true;
				break;
			}
			case EDrawCommand::AmbientLight:
			{
				const auto Value = Cmd.Read<FDrawAmbientLightData>(); // 全体の環境光。
				if ( !NMath::IsFinite( Value.Color[0] ) || !NMath::IsFinite( Value.Color[1] ) || !NMath::IsFinite( Value.Color[2] ) )
				{
					return "環境光に有限でない値があります。";
				}
				CurrentLights.Ambient = ToColor( Value.Color );
				bRestoreLights = bLightsChanged = true;
				break;
			}
			case EDrawCommand::PushLight:
			{
				const auto Data = Cmd.Read<FDrawLightData>(); // 転送用に値で保持し、有効範囲だけを参照する。
				if ( Data.Type < 0 || Data.Type > static_cast<int32>( EDrawLightType::Spot ) || !ReadLight( Data ).IsValid() )
				{
					return "有効な方向光・点光源・スポットライトを指定してください。";
				}
				CurrentLights.Stack.Add( Data );
				bRestoreLights = bLightsChanged = true;
				break;
			}
			case EDrawCommand::PopLight:
				if ( !CurrentLights.Stack.IsEmpty() )
				{
					CurrentLights.Stack.Pop();
				}
				bRestoreLights = bLightsChanged = true;
				break;
			default: return "モデルシーンで扱えない描画命令です。";
			}
			return nullptr;
		}

		FModelSceneCommandsData& Next; // 成功するまで呼び出し元に見せない結果。
		const FModelSceneCommandsData* Previous; // 同じ登録元の前回の結果。初回は空。
		IStaticModelSource& Models; // 現在の個体をゲームスレッドで照会する窓口。
		ITextureDrawSource* Textures; // 画像の不透明度を確認する窓口。
		TMap<int32, TArray<FBoundMaterial>> BoundMaterials; // 個体を発行した番号ごとの置換。
		TArray<FModelSceneDrawRange> BoundTranslucent; // 通常と置換を合わせた個体順を作る作業領域。
		FVector3 CameraForward; // 配置の奥行きを同じ単位で比較するカメラの前方。
		TMap<int32, FResolvedModel> ByHandle; // 同じ形状の別個体でも、不透明度は個体ごとに保持する。
		FSceneLightState CurrentLights; // 現在の照明状態。
		FSceneLightState FirstLights; // 最初のモデルに適用された照明状態。
		bool bRestoreLights = false; // 個体側が光を変えた場合だけ、次の範囲の前にビューの照明を複写する。
		bool bLightsChanged = false; // 変更がなければ個体ごとの全灯比較を省く。
		int32 SpanFirstInstance = 0; // 今の範囲に入る前に収集済みだった個体数。
		bool bInScene = false; // BeginScene3D から EndScene3D の間。
		bool bEnded = false; // 記録済みの範囲の後にモデル・二番目の範囲を追加させない。
		bool bPendingKey = false; // 次のモデルだけに適用するキーがある。
		FDrawSceneKeyData PendingKey; // 次のモデルの明示分類と、半透明時の並べ替えに使う奥行き。
	};
}

bool CModelSceneCommands::Capture( const FDrawSpan& Commands, const FCamera& Camera, const FCameraViewport& Viewport, IStaticModelSource& Models, ITextureDrawSource* Textures, FString* OutMessage )
{
	return CaptureSpans( { &Commands, 1 }, {}, Camera, Viewport, Models, Textures, OutMessage );
}

bool CModelSceneCommands::CaptureSpans( TArrayView<const FDrawSpan> Spans, const FDrawSpan& ViewState, const FCamera& Camera, const FCameraViewport& Viewport, IStaticModelSource& Models, ITextureDrawSource* Textures, FString* OutMessage, TArrayView<const FModelSceneMaterialBinding> MaterialBindings )
{
	if ( !IsInGameThread() )
	{
		return Reject( OutMessage, "モデルシーンの取り込みにはゲームスレッドが必要です。" );
	}
	if ( !Camera.IsValid() || Camera.Projection != ECameraProjection::Perspective || !Viewport.IsValid() )
	{
		return Reject( OutMessage, "有効な透視カメラと描画先の大きさを指定してください。" );
	}
	if ( !Spans.GetData() || Spans.Num() <= 0 )
	{
		return Reject( OutMessage, "描画命令がありません。" );
	}
	auto Next = MakeShared<FModelSceneCommandsData>(); // 旧版を変えずに新しい個体集合を組み立てる。
	Next->Camera = Camera;
	Next->Viewport = Viewport;
	Next->ModelSource = &Models;
	Next->TextureSource = Textures;
	const bool bSameSource = Data && Data->ModelSource == &Models && Data->TextureSource == Textures; // 別のバックエンドで発行した画像番号を混在させない。
	CModelSceneReader Reader( *Next, bSameSource ? Data.Get() : nullptr, Models, Textures ); // この命令列だけに有効な照明・形状の作業領域。
	if ( !Reader.ReadBindings( MaterialBindings, OutMessage ) || !Reader.Read( Spans, ViewState, OutMessage ) )
	{
		return false;
	}
	Data = MoveTemp( Next );
	if ( OutMessage )
	{
		OutMessage->Reset();
	}
	return true;
}

const FCamera& CModelSceneCommands::GetCamera() const { return Data->Camera; }
const FCameraViewport& CModelSceneCommands::GetViewport() const { return Data->Viewport; }
const TArray<FLight>& CModelSceneCommands::GetLights() const { return Data->Lights; }
const FColor& CModelSceneCommands::GetAmbient() const { return Data->Ambient; }
int32 CModelSceneCommands::GetNumModels() const { return Data ? Data->Instances.Num() : 0; }
const FStaticModelPassMesh& CModelSceneCommands::GetMesh( int32 Index ) const { return Data->Instances[Index].Mesh; }
const FMatrix4x4& CModelSceneCommands::GetWorld( int32 Index ) const { return Data->Instances[Index].World; }
int32 CModelSceneCommands::GetLevel( int32 Index ) const { return Data->Instances[Index].Level; }
float32 CModelSceneCommands::GetOpacity( int32 Index ) const { return Data->Instances[Index].Opacity; }
const TArray<FModelSceneDrawRange>& CModelSceneCommands::GetOpaqueRanges() const
{
	static const TArray<FModelSceneDrawRange> Empty; // 初回取り込み前には深度を書く面がない。
	return Data ? Data->OpaqueRanges : Empty;
}
const TArray<FModelSceneDrawRange>& CModelSceneCommands::GetTranslucentRanges() const
{
	static const TArray<FModelSceneDrawRange> Empty; // 初回取り込み前には合成する面がない。
	return Data ? Data->TranslucentRanges : Empty;
}
TArrayView<const FModelSceneSurfaceDraw> CModelSceneCommands::GetBoundSurfaces() const
{
	return Data ? TArrayView<const FModelSceneSurfaceDraw>( Data->BoundSurfaces ) : TArrayView<const FModelSceneSurfaceDraw>();
}

const TArray<int32>& CModelSceneCommands::GetTranslucentOrder() const
{
	static const TArray<int32> Empty; // 初回取り込み前には描く個体がない。
	return Data ? Data->TranslucentOrder : Empty;
}
