// SPDX-License-Identifier: MIT
#include "WorldCapture.h"

#include "Library/Core/Collection/Map.h"
#include "Library/Core/Collection/Set.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/Animation/ModelAnimator.h"
#include "Library/Framework/Asset/AssetRef.h"
#include "Library/Framework/Component/TransformComponent.h"
#include "Library/Framework/Effect/EffectComponent.h"
#include "Library/Framework/Asset/Texture/Texture.h"
#include "Library/Framework/Render/Camera/Billboard.h"
#include "Library/Framework/World/Definition/WorldHierarchy.h"
#include "Library/Framework/World/Definition/WorldValidate.h"
#include "Library/Framework/World/Runtime/WorldScriptRegistry.h"
#include "Library/Framework/World/Runtime/WorldSpawner.h"

namespace
{
	// 出力順と参照の解決を分ける。走査中はシーンや元の定義に書き込まない。
	struct FCaptureRow
	{
		const CGameObject* Object = nullptr; // 無効のまま残す定義だけは実体がない。
		const FWorldObject* Source = nullptr; // 直接生成した物体では省略できる。
		uint64 Group = 0; // 同じ定義の二度目の配置と最初の配置を区別する。直接生成は 0。
		int32 Id = WorldNoId; // 親とエフェクトの参照を解決する保存先の番号。
	};

	// 再生中のワールドを優先する。通常起動では最初の配置の設定と番号を引き継ぐ。
	const FWorldDefinition* FindPrimaryWorld( const CScene& Scene )
	{
		const FWorldDefinition* First = nullptr; // 画面が未設定でも、配置元の照明や未知の項目を保存する。
		for ( const auto& Object : Scene.GetObjects() )
		{
			if ( !Object->IsAlive() )
			{
				continue;
			}
			if ( const auto* Excluded = Object->GetData<FWorldCaptureExclusion>() )
			{
				if ( Excluded->PlayDefinition )
				{
					return Excluded->PlayDefinition.Get();
				}
				continue;
			}
			if ( const auto* Ref = Object->GetData<FWorldObjectRef>(); !First && Ref )
			{
				First = Ref->World.Get();
			}
		}
		return First;
	}

	// 無効なため最初から置かなかった部分を残す。実行中に消えた親の下は復活させない。
	TSet<int32> FindInactiveObjects( const FWorldDefinition& World, const TMap<int32, const CGameObject*>& Live )
	{
		TSet<int32> Inactive; // 親を先に調べ、無効な親の子孫にも同じ扱いを伝える。
		if ( Live.Num() != World.Objects.Num() )
		{
			const auto Order = NWorld::ComputeSpawnOrder( World, false ); // 無効を含む階層順。
			for ( int32 Index : Order.Order )
			{
				const auto& Item = World.Objects[Index]; // 実際に置かれた物体は生存中の状態を優先する。
				if ( !Live.Contains( Item.Id ) && ( Inactive.Contains( Item.Parent ) || ( !Item.bEnabled && ( Item.Parent == WorldNoId || Live.Contains( Item.Parent ) ) ) ) )
				{
					Inactive.Add( Item.Id );
				}
			}
		}
		return Inactive;
	}

	// 同じワールドの複数の配置を分け、それぞれで無効な定義と削除された実体を区別する。
	struct FCapturePlacement
	{
		const FWorldDefinition* World = nullptr; // 配置時に使った定義。
		uint64 Group = 0; // 同じ定義を配置するたびに異なる番号。
		TMap<int32, const CGameObject*> Live; // 定義上の番号から実行中の物体を引く。
	};

	// 再生元、追加のワールド、直接生成した物体の順で、配置ごとに元の並びを維持する。
	bool GatherRows( const CScene& Scene, const FWorldDefinition* Primary, const FWorldDefinition& Destination, TArray<FCaptureRow>& Rows, FString& Error )
	{
		TArray<FCapturePlacement> Placements; // 同じ定義を複数回配置しても順番が変わらない。
		TMap<uint64, int32> Indices; // 配置ごとの作業領域への添字。
		TArray<FCaptureRow> Extra; // SpawnObject で直接生成した物体。
		if ( Primary )
		{
			Placements.EmplaceGetRef().World = Primary;
		}
		for ( const auto& Object : Scene.GetObjects() )
		{
			const auto* Ref = Object->GetData<FWorldObjectRef>(); // 二つ目以降の配置元も出力で上書きしない。
			const auto* Excluded = Object->GetData<FWorldCaptureExclusion>(); // 表示専用の物体が保持する定義も保護する。
			if ( ( Ref && Ref->World.Get() == &Destination ) || ( Excluded && Excluded->PlayDefinition.Get() == &Destination ) )
			{
				Error = "再生に使っている定義を保存先にはできません。";
				return false;
			}
			if ( !Object->IsAlive() || Excluded )
			{
				continue;
			}
			if ( !Ref )
			{
				const auto* Source = Object->GetData<FWorldObject>(); // 直接生成では素材や番号の指定を省略できる。
				Extra.Add( FCaptureRow{ Object.Get(), Source, 0, Source ? Source->Id : WorldNoId } );
				continue;
			}
			if ( !Ref->World || !Ref->InstanceId )
			{
				Error = "配置元のワールドが見つかりません。";
				return false;
			}
			int32 Index = Indices.FindRef( Ref->InstanceId, INDEX_NONE ); // シーンの物体順に配置を登録する。
			if ( Index == INDEX_NONE )
			{
				const bool bFirst = Primary && Ref->World.Get() == Primary && !Placements[0].Group; // 最初の配置だけ元の番号を維持する。
				Index = bFirst ? 0 : Placements.Num();
				if ( !bFirst )
				{
					Placements.EmplaceGetRef().World = Ref->World.Get();
				}
				Placements[Index].Group = Ref->InstanceId;
				Indices.Add( Ref->InstanceId, Index );
			}
			auto& Placement = Placements[Index]; // 異なる定義や重複番号を上書きせずに検出する。
			if ( Placement.World != Ref->World.Get() || Placement.Live.Contains( Ref->ObjectId ) )
			{
				Error = "配置元の番号が重複しています。";
				return false;
			}
			Placement.Live.Add( Ref->ObjectId, Object.Get() );
		}

		for ( int32 Index = 0; Index < Placements.Num(); ++Index )
		{
			const auto& Placement = Placements[Index]; // 配置元を一度だけ走査する。
			const auto Inactive = FindInactiveObjects( *Placement.World, Placement.Live ); // 無効な配置の子孫も維持する。
			int32 Matched = 0; // 配置後に元の番号が変わった場合の取りこぼしを検出する。
			for ( const auto& Item : Placement.World->Objects )
			{
				const auto* Object = Placement.Live.FindRef( Item.Id ); // 消えた物体は再生成しない。
				if ( Object || Inactive.Contains( Item.Id ) )
				{
					Rows.Add( FCaptureRow{ Object, &Item, Placement.Group, Index == 0 ? Item.Id : WorldNoId } );
					Matched += Object != nullptr;
				}
			}
			if ( Matched != Placement.Live.Num() )
			{
				Error = "配置元の番号が変わったため、実行中の物体を照合できません。";
				return false;
			}
		}
		Rows.Append( Extra );
		return true;
	}

	// ワールド内の参照は配置ごとに、実際の親子関係はシーンの通し番号で解決する。
	struct FCaptureIds
	{
		TMap<uint64, int32> Live; // 実体の番号から保存先の番号へ。
		TMap<uint64, TMap<int32, int32>> Groups; // 同じワールドを二度配置しても参照先を混ぜない。
		TSet<int32> Used; // 指定された番号の重複と参照切れを検出する。

		// 配置の内側にある元の番号を保存先に移す。直接生成した物体は最初のワールドの番号も参照できる。
		int32 Resolve( uint64 Group, int32 OldId ) const
		{
			if ( Group == 0 && Used.Contains( OldId ) )
			{
				return OldId;
			}
			const auto* GroupIds = Groups.Find( Group ); // 同じワールドを二度置いたときも各自の参照だけをたどる。
			return GroupIds ? GroupIds->FindRef( OldId ) : WorldNoId;
		}

		// 固定番号を予約してから、シーン内で再利用されない番号を足す。桁あふれは保存前に断る。
		bool Assign( TArray<FCaptureRow>& Rows, int32& NextId )
		{
			constexpr int32 Limit = TNumericLimits<int32>::Max(); // 次回の編集時に使う番号も確保する。
			for ( const auto& Row : Rows )
			{
				if ( Row.Id != WorldNoId )
				{
					if ( Row.Id < 0 || Row.Id >= Limit - 1 || !Used.Add( Row.Id ) )
					{
						return false;
					}
					NextId = NMath::Max( NextId, Row.Id + 1 );
				}
			}
			const int32 Offset = NextId - 1; // 途中で一つ消えても後続の実体の番号を詰めない。
			for ( auto& Row : Rows )
			{
				if ( Row.Id == WorldNoId && Row.Object )
				{
					if ( Row.Object->GetId() >= static_cast<uint64>( Limit - 1 - Offset ) )
					{
						return false;
					}
					Row.Id = Offset + static_cast<int32>( Row.Object->GetId() );
					Used.Add( Row.Id );
					NextId = NMath::Max( NextId, Row.Id + 1 );
				}
				if ( Row.Object )
				{
					Live.Add( Row.Object->GetId(), Row.Id );
				}
			}
			for ( auto& Row : Rows )
			{
				if ( Row.Id == WorldNoId )
				{
					// 追加したワールドの無効な配置には実体の番号がない。生きている全物体の後に割り当てる。
					if ( NextId >= Limit - 1 )
					{
						return false;
					}
					Row.Id = NextId++;
					Used.Add( Row.Id );
				}
				if ( Row.Source && Row.Source->Id != WorldNoId )
				{
					Groups.FindOrAdd( Row.Group ).Add( Row.Source->Id, Row.Id );
				}
			}
			return true;
		}
	};

	// 直接生成したモデルや画像板の素材参照を補う。元の配置にしかない材質やアニメーション集も残す。
	void CaptureAppearance( const CGameObject& Object, FWorldObject& Item )
	{
		const auto* Ref = Object.GetData<FWorldObjectRef>(); // クラスが一時的に置き換えた場合は配置元の表示を残す。
		if ( const auto* Animator = Object.GetData<FModelAnimator>(); !( Ref && Ref->bModelFromClass ) && Animator && Animator->Instance && Animator->Instance->GetSource() )
		{
			auto& Model = Item.Model ? *Item.Model : Item.Model.Emplace(); // 再生中の姿勢そのものはワールドの初期値に含めない。
			const FString& File = Animator->Instance->GetSource()->GetPath(); // 差し替え後のモデルを再生時にも使う。
			if ( !File.IsEmpty() )
			{
				Model.Path = NAssetRef::MakeReferencePath( File );
			}
			Model.Speed = Animator->Speed;
			Model.Clip = Animator->GetCurrentClip();
		}
		if ( const auto* Board = Object.GetData<FBillboard>(); Board && Board->Texture )
		{
			auto& Spec = Item.Billboard ? *Item.Billboard : Item.Billboard.Emplace(); // 既存の画像の範囲指定も保持する。
			if ( !Board->Texture->GetPath().IsEmpty() )
			{
				Spec.Texture = NAssetRef::MakeReferencePath( Board->Texture->GetPath() );
			}
			Spec.Mode = Board->Orient == EDrawQuadOrient::Fixed ? EWorldBillboardMode::World : ( Board->Orient == EDrawQuadOrient::CameraY ? EWorldBillboardMode::CameraY : EWorldBillboardMode::Camera );
			Spec.Size = Board->Size;
			Spec.Pivot = Board->Pivot;
			Spec.Tint = Board->Tint;
			Spec.bFlipX = Board->bFlipX;
			Spec.bFlipY = Board->bFlipY;
			if ( Board->U0 == 0 && Board->V0 == 0 && Board->U1 == 1 && Board->V1 == 1 )
			{
				// 全体表示に戻したときは配置時の切り抜き範囲を復活させない。
				Spec.bUseRect = false;
				Spec.RectX = Spec.RectY = Spec.RectWidth = Spec.RectHeight = 0;
			}
			else if ( Board->U0 >= 0 && Board->V0 >= 0 && Board->U1 <= 1 && Board->V1 <= 1 && Board->U0 < Board->U1 && Board->V0 < Board->V1 )
			{
				const int32 Width = Board->Texture->GetWidth(); // 画像内の割合をピクセルの範囲へ戻す。
				const int32 Height = Board->Texture->GetHeight(); // 読み込み中は定義の範囲を使う。
				if ( Width > 0 && Height > 0 )
				{
					Spec.RectX = NMath::RoundToInt( Board->U0 * Width );
					Spec.RectY = NMath::RoundToInt( Board->V0 * Height );
					Spec.RectWidth = NMath::RoundToInt( Board->U1 * Width ) - Spec.RectX;
					Spec.RectHeight = NMath::RoundToInt( Board->V1 * Height ) - Spec.RectY;
					Spec.bUseRect = Spec.RectWidth > 0 && Spec.RectHeight > 0;
				}
			}
		}
	}

	// 実行中に対象が変わった場合も新しい番号を使う。削除された終点は他の物体へ付け替えない。
	bool CaptureEffect( const FCaptureRow& Row, const FCaptureIds& Ids, FWorldObject& Item )
	{
		const auto* Part = Row.Object ? Row.Object->GetComponent<CEffectComponent>() : nullptr; // 素材がなく再生できなかった場合も定義は保持する。
		if ( Part && !Part->GetPath().IsEmpty() )
		{
			const auto& Params = Part->GetParams(); // 定義のシードは符号付きで保存する。
			if ( Params.Seed > static_cast<uint32>( TNumericLimits<int32>::Max() ) )
			{
				return false;
			}
			auto& Effect = Item.Effect ? *Item.Effect : Item.Effect.Emplace(); // 自動再生の指定は配置から引き継ぐ。
			Effect.Path = NAssetRef::MakeReferencePath( Part->GetPath() );
			Effect.Speed = Params.Speed;
			Effect.Scale = Params.Scale;
			Effect.Seed = static_cast<int32>( Params.Seed );
			Effect.Loop = Params.Loop;
			// 無効な終点は配置時に接続されない。実行中に変更がなければ元の参照とずれを引き継ぐ。
			if ( !Part->WasTargetConfigured() && Effect.Target != WorldNoId )
			{
				Effect.Target = Ids.Resolve( Row.Group, Effect.Target );
				if ( Effect.Target != WorldNoId )
				{
					return true;
				}
			}
			const auto Target = Part->GetTargetObject(); // 破棄済みや他のシーンの物体は対象外。
			Effect.Target = Target && Target->GetScene() == Row.Object->GetScene() ? Ids.Live.FindRef( Target->GetId() ) : WorldNoId;
			Effect.TargetOffset = Effect.Target != WorldNoId ? Part->GetTargetOffset() : FVector3::Zero;
			return true;
		}
		if ( Item.Effect && Item.Effect->Target != WorldNoId )
		{
			Item.Effect->Target = Ids.Resolve( Row.Group, Item.Effect->Target );
		}
		return true;
	}

	// 保存対象の親には相対姿勢を、対象外の親を持つ物体にはワールド姿勢を記録する。
	bool CaptureLiveObject( const CGameObject& Object, const FCaptureIds& Ids, FWorldObject& Item )
	{
		if ( Object.HasCustomName() || Item.Name.IsEmpty() )
		{
			Item.Name = Object.GetName();
		}
		const auto* Parent = Object.GetParent(); // 設置後の付け替えも反映する。
		Item.Parent = Parent ? Ids.Live.FindRef( Parent->GetId() ) : WorldNoId;
		if ( const auto* Transform = Object.GetComponent<CTransformComponent>() )
		{
			const auto Value = Parent && Item.Parent == WorldNoId ? Transform->GetWorldTransform() : Transform->GetLocalTransform(); // 出力する親に対応した姿勢。
			if ( !NMath::IsFinite( Value.Rotation.LengthSquared() ) || Value.Rotation.LengthSquared() <= 0 )
			{
				return false;
			}
			Item.Transform = FWorldTransform::FromTransform( Value );
		}
		// 判定を無効にした配置にはクラス既定の形状だけが残る。同じ動的剛体でも配置した形状に上書きしない。
		const auto* Ref = Object.GetData<FWorldObjectRef>(); // C++ から直接作った配置ではクラスとの優先関係はない。
		if ( const auto* Collider = Object.GetData<FWorldCollider>(); Item.Collider && Collider && ( !Ref || Ref->bColliderFromPlacement ) && Item.Collider->bSimulatePhysics == Collider->bSimulatePhysics )
		{
			Item.Collider = *Collider;
		}
		CaptureAppearance( Object, Item );
		return CWorldScriptRegistry::CaptureProperties( Object, Item );
	}
}

bool NWorld::CaptureScene( const CScene& Scene, FWorldDefinition& Out, FString& OutError )
{
	if ( !IsInGameThread() )
	{
		NGameThread::ReportWrongThread( __FUNCTION__ );
		OutError = "ワールドの記録はゲームスレッドから呼び出してください。";
		return false;
	}
	const auto* Primary = FindPrimaryWorld( Scene ); // 元の設定だけを引き継ぎ、物体は生存状況から組み立て直す。
	FWorldDefinition Result; // 途中で失敗した場合に出力先の内容を保つ。
	Result.Name = Scene.GetName();
	if ( Primary )
	{
		Result.Version = Primary->Version;
		Result.Name = Primary->Name;
		Result.NextId = NMath::Max( Primary->NextId, 1 );
		Result.Settings = Primary->Settings;
		Result.Extra = Primary->Extra;
	}

	TArray<FCaptureRow> Rows; // 順序と番号が決まるまで、メッシュを含む定義は複製しない。
	Rows.Reserve( Scene.GetNumObjects() );
	if ( !GatherRows( Scene, Primary, Out, Rows, OutError ) )
	{
		return false;
	}
	FCaptureIds Ids; // 子が親よりも早く作られた場合にも対応する。
	if ( Result.NextId == TNumericLimits<int32>::Max() || !Ids.Assign( Rows, Result.NextId ) )
	{
		OutError = "配置番号が重複しているか、保存できる範囲を超えています。";
		return false;
	}

	Result.Objects.Reserve( Rows.Num() );
	for ( const auto& Row : Rows )
	{
		auto& Item = Result.Objects.EmplaceGetRef(); // 素材、タグ、未知の部品などは配置時の値を使う。
		if ( Row.Source )
		{
			Item = *Row.Source;
		}
		Item.Id = Row.Id;
		if ( !Row.Object && Item.Parent != WorldNoId )
		{
			// 無効な子は実行時の親を持たないので、配置元の番号から解決する。
			Item.Parent = Ids.Resolve( Row.Group, Item.Parent );
		}
		// オブジェクト参照は 0 を保存できないので、消えた物体を指す項目だけ取り除く。
		for ( int32 Index = Item.Props.Num() - 1; Index >= 0; --Index )
		{
			auto& Prop = Item.Props[Index]; // 数値のプロパティは番号と同じ値でも変更しない。
			if ( Prop.Type == EWorldPropType::Object )
			{
				Prop.ObjectId = Ids.Resolve( Row.Group, Prop.ObjectId );
				if ( Prop.ObjectId == WorldNoId )
				{
					Item.Props.RemoveAt( Index );
				}
			}
		}
		if ( ( Row.Object && !CaptureLiveObject( *Row.Object, Ids, Item ) ) || !CaptureEffect( Row, Ids, Item ) )
		{
			OutError = FString::Printf( "配置 #%d 「%s」の姿勢、スクリプトまたは効果を保存できません。", Item.Id, *Item.Name );
			return false;
		}
	}
	for ( const auto& Issue : ValidateWorld( Result, nullptr ) )
	{
		if ( Issue.Severity == EWorldIssueSeverity::Error )
		{
			OutError = Issue.ToDisplayString();
			return false;
		}
	}
	Out = MoveTemp( Result );
	OutError.Reset();
	return true;
}
