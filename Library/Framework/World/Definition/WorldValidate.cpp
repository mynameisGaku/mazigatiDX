#include "WorldValidate.h"

#include "Library/Core/Collection/Set.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/World/Runtime/WorldCollision.h"


#include "Library/Framework/Audio/AudioTypes.h"
#include "Library/Framework/Effect/EffectBackend.h"
#include "Library/Framework/World/Definition/WorldHierarchy.h"

const char* ToString( EWorldIssueSeverity Severity )
{
	return Severity == EWorldIssueSeverity::Error ? "Error" : "Warning";
}

const char* ToString( EWorldIssueCode Code )
{
	switch ( Code )
	{
	case EWorldIssueCode::NewerVersion: return "NewerVersion";
	case EWorldIssueCode::InvalidId: return "InvalidId";
	case EWorldIssueCode::DuplicateId: return "DuplicateId";
	case EWorldIssueCode::NextIdTooSmall: return "NextIdTooSmall";
	case EWorldIssueCode::EmptyRuleTag: return "EmptyRuleTag";
	case EWorldIssueCode::ShadowedRule: return "ShadowedRule";
	case EWorldIssueCode::SelfParent: return "SelfParent";
	case EWorldIssueCode::MissingParent: return "MissingParent";
	case EWorldIssueCode::ParentCycle: return "ParentCycle";
	case EWorldIssueCode::EmptyTag: return "EmptyTag";
	case EWorldIssueCode::DuplicateTag: return "DuplicateTag";
	case EWorldIssueCode::EmptyPropName: return "EmptyPropName";
	case EWorldIssueCode::DuplicatePropName: return "DuplicatePropName";
	case EWorldIssueCode::BadPropValue: return "BadPropValue";
	case EWorldIssueCode::MissingObjectReference: return "MissingObjectReference";
	case EWorldIssueCode::NonFiniteValue: return "NonFiniteValue";
	case EWorldIssueCode::ZeroScale: return "ZeroScale";
	case EWorldIssueCode::EmptyAssetPath: return "EmptyAssetPath";
	case EWorldIssueCode::MissingAsset: return "MissingAsset";
	case EWorldIssueCode::BadCamera: return "BadCamera";
	case EWorldIssueCode::BadPostProcessVolume: return "BadPostProcessVolume";
	case EWorldIssueCode::BadActorClass: return "BadActorClass";
	case EWorldIssueCode::BadScript: return "BadScript";
	case EWorldIssueCode::DuplicateScript: return "DuplicateScript";
	case EWorldIssueCode::BadBillboard: return "BadBillboard";
	case EWorldIssueCode::BadSound: return "BadSound";
	case EWorldIssueCode::BadEffect: return "BadEffect";
	case EWorldIssueCode::BadCollider: return "BadCollider";
	case EWorldIssueCode::BadModel: return "BadModel";
	case EWorldIssueCode::BadMesh: return "BadMesh";
	case EWorldIssueCode::BadPrefab: return "BadPrefab";
	case EWorldIssueCode::CollisionWithoutCollider: return "CollisionWithoutCollider";
	case EWorldIssueCode::UnsupportedComponent: return "UnsupportedComponent";
	}
	return "?";
}

FString FWorldIssue::ToDisplayString() const
{
	FString Where;
	if ( ObjectId != WorldNoId )
	{
		Where = FString::Printf( " #%d", ObjectId );
	}
	return FString::Printf( "[%s]%s: %s", ToString( Severity ), *Where, *Message );
}

namespace
{
	bool IsFinite( float32 Value ) { return NMath::IsFinite( Value ); }
	bool IsFinite( const FVector3& V ) { return IsFinite( V.x ) && IsFinite( V.y ) && IsFinite( V.z ); }

	struct FReporter
	{
		TArray<FWorldIssue> Issues;

		void Add( EWorldIssueSeverity Severity, EWorldIssueCode Code, int32 ObjectId, const FString& Message, const FString& JapaneseMessage )
		{
			FWorldIssue Issue;
			Issue.Severity = Severity;
			Issue.Code = Code;
			Issue.ObjectId = ObjectId;
			Issue.Message = Message;
			Issue.JapaneseMessage = JapaneseMessage;
			Issues.Add( Issue );
		}
		void Error( EWorldIssueCode Code, int32 ObjectId, const FString& Message, const FString& JapaneseMessage = FString() ) { Add( EWorldIssueSeverity::Error, Code, ObjectId, Message, JapaneseMessage ); }
		void Warning( EWorldIssueCode Code, int32 ObjectId, const FString& Message, const FString& JapaneseMessage = FString() ) { Add( EWorldIssueSeverity::Warning, Code, ObjectId, Message, JapaneseMessage ); }
	};

	// 必須のアセットのパスを確かめる（空・無い）
	void CheckAsset( FReporter& Report, const IWorldAssetQuery* Assets, int32 ObjectId, const char* What, const char* JapaneseWhat, const FString& Path )
	{
		if ( Path.IsEmpty() )
		{
			Report.Error( EWorldIssueCode::EmptyAssetPath, ObjectId, FString( What ) + " has no file", FString( JapaneseWhat ) + "のファイルが空です" );
			return;
		}
		if ( Assets != nullptr && !Assets->Exists( Path ) )
		{
			Report.Error( EWorldIssueCode::MissingAsset, ObjectId, FString( What ) + " file '" + Path + "' was not found", FString( JapaneseWhat ) + "のファイル「" + Path + "」が見つかりません" );
		}
	}

	// 省略できるアセットのパス（空ならよい。あれば、あることを確かめる）
	void CheckOptionalAsset( FReporter& Report, const IWorldAssetQuery* Assets, int32 ObjectId, const char* What, const char* JapaneseWhat, const FString& Path )
	{
		if ( Path.IsEmpty() || Assets == nullptr )
		{
			return;
		}
		if ( !Assets->Exists( Path ) )
		{
			Report.Error( EWorldIssueCode::MissingAsset, ObjectId, FString( What ) + " file '" + Path + "' was not found", FString( JapaneseWhat ) + "のファイル「" + Path + "」が見つかりません" );
		}
	}

	// 入れ子（Prefab）をたどって、循環・深すぎる入れ子を探す。見つかったら、道筋（"A -> B -> A"）を返す。Stack は、いま見ているワールドまでの道筋
	enum class EPrefabProblem : uint8 { None, Loop, TooDeep };

	// SelfKey は、検証しているワールド自身のファイル（正規化したもの。分からなければ空）。Stack は、そこから入れ子をたどってきた、入れ子のファイル（SelfKey を含まない）
	EPrefabProblem FindPathProblem( const FString& Path, const IWorldAssetQuery& Assets, const FString& SelfKey, TArray<FString>& Stack, FString& OutChain )
	{
		const FString Key = NWorld::NormalizeAssetPath( Path );
		bool bLoop = !SelfKey.IsEmpty() && Key == SelfKey;
		for ( const FString& Visited : Stack )
		{
			bLoop = bLoop || Visited == Key;
		}
		if ( bLoop )
		{
			OutChain = SelfKey;
			for ( const FString& Visited : Stack )
			{
				OutChain += ( OutChain.IsEmpty() ? "" : " -> " ) + Visited;
			}
			OutChain += ( OutChain.IsEmpty() ? "" : " -> " ) + Key;
			return EPrefabProblem::Loop;
		}
		if ( Stack.Num() >= WorldMaxPrefabDepth )
		{
			OutChain = Key;
			return EPrefabProblem::TooDeep;
		}
		const FWorldDefinition* Nested = Assets.GetWorld( Path );
		if ( Nested == nullptr )
		{
			return EPrefabProblem::None;
		}
		Stack.Add( Key );
		EPrefabProblem Problem = EPrefabProblem::None;
		for ( const FWorldObject& Object : Nested->Objects )
		{
			if ( !Object.Prefab.IsSet() || Object.Prefab.GetValue().Path.IsEmpty() )
			{
				continue;
			}
			Problem = FindPathProblem( Object.Prefab.GetValue().Path, Assets, SelfKey, Stack, OutChain );
			if ( Problem != EPrefabProblem::None )
			{
				break;
			}
		}
		Stack.RemoveAt( Stack.Num() - 1 );
		return Problem;
	}

	void CheckObject( FReporter& Report, const FWorldDefinition& World, const FWorldObject& Object, const IWorldAssetQuery* Assets, const FString& WorldPath )
	{
		const int32 Id = Object.Id;

		// 値
		if ( !IsFinite( Object.Transform.Position ) || !IsFinite( Object.Transform.RotationDegrees ) || !IsFinite( Object.Transform.Scale ) )
		{
			Report.Error( EWorldIssueCode::NonFiniteValue, Id, "the transform has a value that is not a finite number", "位置・回転・スケールに、数として扱えない値があります" );
		}
		else if ( Object.Transform.Scale.x == 0.0f || Object.Transform.Scale.y == 0.0f || Object.Transform.Scale.z == 0.0f )
		{
			Report.Warning( EWorldIssueCode::ZeroScale, Id, "the scale has a 0 component (the object collapses to a plane or a point)", "スケールに 0 の軸があるので、平面か点につぶれます" );
		}

		// 型名の書式だけを調べる。実行中のゲームで生成できるかは配置時に判定する。
		if ( !Object.ActorClass.IsEmpty() && !NWorld::IsValidClassName( Object.ActorClass ) )
		{
			Report.Error( EWorldIssueCode::BadActorClass, Id, "アクターの型名が不正です「" + Object.ActorClass + "」" );
		}
		TSet<FString> Scripts; // 同じアクターに指定済みのスクリプト。
		for ( const FString& Script : Object.Scripts )
		{
			if ( !NWorld::IsValidClassName( Script ) )
			{
				Report.Error( EWorldIssueCode::BadScript, Id, "スクリプトの型名が不正です「" + Script + "」" );
			}
			else if ( !Scripts.Add( Script ) )
			{
				Report.Error( EWorldIssueCode::DuplicateScript, Id, "同じスクリプトが重複しています「" + Script + "」" );
			}
		}

		for ( const auto& [ClassName, Values] : Object.ClassProperties )
		{
			if ( !NWorld::IsValidClassName( ClassName ) )
			{
				Report.Error( EWorldIssueCode::BadPropValue, Id, "配置設定の型名が不正です「" + ClassName + "」" );
			}
			TSet<FString> Names; // 同じ型でのみ重複を調べ、通常のプロパティとも区別する。
			for ( const FWorldProp& Prop : Values )
			{
				if ( !NWorld::IsValidClassProp( Prop ) )
				{
					Report.Error( EWorldIssueCode::BadPropValue, Id, "配置設定の名前または値が不正です「" + ClassName + "." + Prop.Name + "」" );
				}
				else if ( !Names.Add( Prop.Name ) )
				{
					Report.Error( EWorldIssueCode::DuplicatePropName, Id, "配置設定が重複しています「" + ClassName + "." + Prop.Name + "」" );
				}
				else if ( Prop.Type == EWorldPropType::Asset && !Prop.StringValue.IsEmpty() && Assets && !Assets->Exists( Prop.StringValue ) )
				{
					Report.Error( EWorldIssueCode::MissingAsset, Id, "「" + ClassName + "." + Prop.Name + "」のアセットがありません「" + Prop.StringValue + "」" );
				}
			}
		}

		// タグ
		for ( int32 i = 0; i < Object.Tags.Num(); ++i )
		{
			const FString& Tag = Object.Tags[i];
			if ( Tag.TrimStartAndEnd().IsEmpty() || Tag != Tag.TrimStartAndEnd() )
			{
				Report.Warning( EWorldIssueCode::EmptyTag, Id, "a tag is empty or has spaces around it ('" + Tag + "')", "タグ「" + Tag + "」が空か、前後に空白があります" );
			}
			for ( int32 j = 0; j < i; ++j )
			{
				if ( Object.Tags[j] == Tag )
				{
					Report.Warning( EWorldIssueCode::DuplicateTag, Id, "the tag '" + Tag + "' is listed more than once", "タグ「" + Tag + "」が重複しています" );
					break;
				}
			}
		}

		// プロパティ
		for ( int32 i = 0; i < Object.Props.Num(); ++i )
		{
			const FWorldProp& Prop = Object.Props[i];
			if ( Prop.Name.IsEmpty() )
			{
				Report.Error( EWorldIssueCode::EmptyPropName, Id, "a property has no name", "名前のないプロパティがあります" );
				continue;
			}
			for ( int32 j = 0; j < i; ++j )
			{
				if ( Object.Props[j].Name == Prop.Name )
				{
					Report.Error( EWorldIssueCode::DuplicatePropName, Id, "the property '" + Prop.Name + "' is defined more than once", "プロパティ「" + Prop.Name + "」が重複しています" );
					break;
				}
			}
			switch ( Prop.Type )
			{
			case EWorldPropType::Float:
				if ( !NMath::IsFinite( Prop.FloatValue ) )
				{
					Report.Error( EWorldIssueCode::BadPropValue, Id, "the property '" + Prop.Name + "' is not a finite number", "プロパティ「" + Prop.Name + "」が、数として扱えない値です" );
				}
				break;
			case EWorldPropType::Vector3:
				if ( !IsFinite( Prop.VectorValue ) )
				{
					Report.Error( EWorldIssueCode::BadPropValue, Id, "the property '" + Prop.Name + "' has a value that is not a finite number", "プロパティ「" + Prop.Name + "」に、数として扱えない値があります" );
				}
				break;
			case EWorldPropType::Asset:
				if ( Prop.StringValue.IsEmpty() )
				{
					Report.Warning( EWorldIssueCode::EmptyAssetPath, Id, "the asset property '" + Prop.Name + "' is empty", "プロパティ「" + Prop.Name + "」のアセットが空です" );
				}
				else if ( Assets != nullptr && !Assets->Exists( Prop.StringValue ) )
				{
					Report.Error( EWorldIssueCode::MissingAsset, Id, "the asset property '" + Prop.Name + "' points to '" + Prop.StringValue + "', which was not found", "プロパティ「" + Prop.Name + "」のアセット「" + Prop.StringValue + "」が見つかりません" );
				}
				break;
			case EWorldPropType::Object:
				if ( Prop.ObjectId == Id )
				{
					Report.Warning( EWorldIssueCode::MissingObjectReference, Id, "the property '" + Prop.Name + "' refers to the object itself", "プロパティ「" + Prop.Name + "」が自分自身を指しています" );
				}
				else if ( World.FindObject( Prop.ObjectId ) == nullptr )
				{
					Report.Error( EWorldIssueCode::MissingObjectReference, Id, FString::Printf( "the property '%s' refers to object #%d, which does not exist", *Prop.Name, Prop.ObjectId ), FString::Printf( "プロパティ「%s」が指すオブジェクト #%d がありません", *Prop.Name, Prop.ObjectId ) );
				}
				break;
			default: break;
			}
		}

		// モデル
		if ( Object.Model.IsSet() )
		{
			const FWorldModel& Model = Object.Model.GetValue();
			CheckAsset( Report, Assets, Id, "the model", "モデル", Model.Path );
			CheckOptionalAsset( Report, Assets, Id, "the animation set", "アニメーションセット", Model.Animations );
			if ( !IsFinite( Model.Speed ) )
			{
				Report.Error( EWorldIssueCode::NonFiniteValue, Id, "the model's animation speed is not a finite number", "モデルのアニメーションの速度が、数として扱えない値です" );
			}
			else if ( !Model.Clip.IsEmpty() && Model.Speed == 0.0f )
			{
				Report.Warning( EWorldIssueCode::BadModel, Id, "the model plays a clip at speed 0 (it will not move)", "モデルのアニメーションの速度が 0 なので、動きません" );
			}
			if ( Model.bInvalidMaterialAssets )
			{
				Report.Error( EWorldIssueCode::BadModel, Id, "Model.MaterialAssets must be an array of material paths", "モデルのマテリアルの一覧を読み込めません。マテリアルを割り当て直してください" );
			}
			for ( const FString& Path : Model.MaterialAssets )
			{
				if ( !NWorld::IsValidMaterialAssetPath( Path ) )
				{
					Report.Error( EWorldIssueCode::BadModel, Id, "Model.MaterialAssets contains an invalid material path", "モデルに割り当てたマテリアルのパスが正しくありません" );
				}
				else
				{
					CheckOptionalAsset( Report, Assets, Id, "the model surface material", "モデルのマテリアル", Path );
				}
			}
			if ( Model.MaterialEffect.IsSet() )
			{
				// disabledでもbinding全体を検証し、項目名を報告へ付ける。
				const FWorldModelMaterialEffect& Binding = Model.MaterialEffect.GetValue();
				for ( const FString& Issue : Binding.Validate() )
				{
					Report.Error( EWorldIssueCode::BadModel, Id, "the model material effect: " + Issue, "モデルの材質効果: " + Issue );
				}
				if ( Binding.Effect.Material.bEnabled )
				{
					if ( Binding.Effect.Material.bDissolve )
					{
						CheckOptionalAsset( Report, Assets, Id, "the model material effect mask", "モデルの材質効果のマスク画像", Binding.Effect.Material.MaskTexture );
					}
					// 正の強度キーがあれば歪み画像の有無を調べる。
					const FEffectUVDistortionDefinition& Distortion = Binding.Effect.Material.Distortion;
					// 正の強度キーによってnoise画像が必要かを記録する。
					bool bNeedsNoiseTexture = false;
					for ( const FEffectScalarCurve::FKey& Key : Distortion.Strength.Keys )
					{
						bNeedsNoiseTexture = bNeedsNoiseTexture || Key.Value > 0.0f;
					}
					if ( Distortion.bEnabled && bNeedsNoiseTexture )
					{
						CheckOptionalAsset( Report, Assets, Id, "the model material effect distortion", "モデルの材質効果のノイズ画像", Distortion.Texture );
					}
				}
			}
		}

		// ビルボード
		if ( Object.Billboard.IsSet() )
		{
			const FWorldBillboard& Board = Object.Billboard.GetValue();
			CheckAsset( Report, Assets, Id, "the billboard's image", "ビルボードの画像", Board.Texture );
			if ( !IsFinite( Board.Size.x ) || !IsFinite( Board.Size.y ) || !IsFinite( Board.Pivot.x ) || !IsFinite( Board.Pivot.y ) )
			{
				Report.Error( EWorldIssueCode::NonFiniteValue, Id, "the billboard has a size or pivot that is not a finite number", "ビルボードの「サイズ」か「ピボット」に、数として扱えない値があります" );
			}
			else
			{
				if ( Board.Size.x <= 0.0f || Board.Size.y <= 0.0f )
				{
					Report.Error( EWorldIssueCode::BadBillboard, Id, "the billboard's size must be greater than 0", "ビルボードの「サイズ」は 0 より大きくしてください" );
				}
				if ( Board.Pivot.x < 0.0f || Board.Pivot.x > 1.0f || Board.Pivot.y < 0.0f || Board.Pivot.y > 1.0f )
				{
					Report.Warning( EWorldIssueCode::BadBillboard, Id, "the billboard's pivot is outside 0..1", "ビルボードの「ピボット」が 0 から 1 の範囲の外にあります" );
				}
			}
			if ( Board.bUseRect && ( Board.RectWidth <= 0 || Board.RectHeight <= 0 || Board.RectX < 0 || Board.RectY < 0 ) )
			{
				Report.Error( EWorldIssueCode::BadBillboard, Id, "the billboard's rectangle must have a positive size and start inside the image", "ビルボードの「切り抜き」は、画像の中から始まる、幅と高さが 1 以上の範囲にしてください" );
			}
			if ( Board.Tint.a == 0 )
			{
				Report.Warning( EWorldIssueCode::BadBillboard, Id, "the billboard is fully transparent (alpha 0)", "ビルボードの色が完全に透明なので、見えません" );
			}
		}

		// 共通項目の範囲は、どちらの部品に設定しても同じ。
		constexpr const char* InvalidPostProcess = "画面効果の混合比・周辺減光・彩度低下は 0～1、露出補正は -4～4、ブルーム強度は 0～8、しきい値は 0～64、自動露出は -16～16（下限≦上限）、目標輝度は 0.001～4、共通・明順応・暗順応の速さは各 0～20、測光下限は 0～99.9%、上限は 0.1～100%（両方指定時の幅は 0.1 ポイント以上）にしてください";
		if ( Object.Camera.IsSet() && !Object.Camera->IsValid() )
		{
			Report.Error( EWorldIssueCode::BadCamera, Id, Object.Camera->PostProcess.IsValid() ? "カメラの縦画角は 1～179 度、手前の距離は 0.001 以上、奥の距離は手前より大きくしてください" : InvalidPostProcess );
		}

		if ( Object.PostProcessVolume.IsSet() && !Object.PostProcessVolume->IsValid() )
		{
			const FWorldPostProcessSettings& Settings = Object.PostProcessVolume.GetValue(); // 箱の大きさや優先度と画面効果の誤りを区別する。
			Report.Error( EWorldIssueCode::BadPostProcessVolume, Id, Settings.IsValid() ? "ポストプロセスボリュームは有限の値で、各軸の半幅は正、半径は 0 以上にしてください" : InvalidPostProcess );
		}

		// 環境音
		if ( Object.Sound.IsSet() )
		{
			const FWorldSound& Sound = Object.Sound.GetValue();
			CheckAsset( Report, Assets, Id, "the sound", "サウンド", Sound.Path );
			EAudioBus Bus = EAudioBus::Ambient;
			if ( !TryParse( Sound.Bus, Bus ) )
			{
				Report.Error( EWorldIssueCode::BadSound, Id, "the sound's bus '" + Sound.Bus + "' is not one of Master, Music, Sfx, Ambient, Voice, Ui", "サウンドの「バス」が「" + Sound.Bus + "」になっています。Master・Music・Sfx・Ambient・Voice・Ui から選んでください" );
			}
			if ( !IsFinite( Sound.Volume ) || !IsFinite( Sound.Pitch ) || !IsFinite( Sound.MinDistance ) || !IsFinite( Sound.MaxDistance ) )
			{
				Report.Error( EWorldIssueCode::NonFiniteValue, Id, "the sound has a value that is not a finite number", "サウンドに、数として扱えない値があります" );
			}
			else
			{
				if ( Sound.Volume < 0.0f )
				{
					Report.Error( EWorldIssueCode::BadSound, Id, "the sound's volume must not be negative", "サウンドの「音量」は 0 以上にしてください" );
				}
				if ( Sound.Pitch <= 0.0f )
				{
					Report.Error( EWorldIssueCode::BadSound, Id, "the sound's pitch must be greater than 0", "サウンドの「ピッチ」は 0 より大きくしてください" );
				}
				if ( Sound.MinDistance < 0.0f || Sound.MaxDistance <= Sound.MinDistance )
				{
					Report.Error( EWorldIssueCode::BadSound, Id, "the sound's MaxDistance must be greater than MinDistance (which must not be negative)", "サウンドの「近距離 / 遠距離」は、近距離を 0 以上、遠距離を近距離より大きくしてください" );
				}
			}
		}

		// エフェクト
		if ( Object.Effect.IsSet() )
		{
			const FWorldEffect& Effect = Object.Effect.GetValue();
			CheckAsset( Report, Assets, Id, "the effect", "エフェクト", Effect.Path );
			if ( Effect.Target != WorldNoId )
			{
				if ( Effect.Target == Id )
				{
					Report.Error( EWorldIssueCode::BadEffect, Id, "エフェクトの対象に自分自身は指定できません" );
				}
				else if ( World.FindObject( Effect.Target ) == nullptr )
				{
					Report.Error( EWorldIssueCode::BadEffect, Id, FString::Printf( "エフェクトの対象オブジェクト #%d が見つかりません", Effect.Target ) );
				}
			}
			if ( !IsFinite( Effect.TargetOffset ) )
			{
				Report.Error( EWorldIssueCode::NonFiniteValue, Id, "エフェクトの対象オフセットに有限でない値があります" );
			}
			if ( !IsFinite( Effect.Scale ) || !IsFinite( Effect.Speed ) )
			{
				Report.Error( EWorldIssueCode::NonFiniteValue, Id, "the effect has a value that is not a finite number", "エフェクトに、数として扱えない値があります" );
			}
			else
			{
				if ( Effect.Scale <= 0.0f )
				{
					Report.Error( EWorldIssueCode::BadEffect, Id, "the effect's scale must be greater than 0", "エフェクトの「スケール」は 0 より大きくしてください" );
				}
				if ( Effect.Speed < 0.0f )
				{
					Report.Error( EWorldIssueCode::BadEffect, Id, "the effect's speed must not be negative", "エフェクトの「速度」は 0 以上にしてください" );
				}
			}
			if ( Effect.Seed < 0 )
			{
				Report.Error( EWorldIssueCode::BadEffect, Id, "the effect's seed must not be negative", "エフェクトの「シード」は 0 以上にしてください" );
			}
			// 扱うバックエンドが無い種類のファイルは、置かれない（外部のライブラリを登録していなければ、ここで分かる）
			if ( !Effect.Path.IsEmpty() && FEffectBackendRegistry::Global().Find( Effect.Path ) == nullptr )
			{
				Report.Warning( EWorldIssueCode::BadEffect, Id, "no effect backend handles '" + Effect.Path + "' (the effect is not placed unless a backend for it is registered)", "「" + Effect.Path + "」を再生できる機能が登録されていないので、エフェクトを置けません" );
			}
		}

		// 入れ子のワールド
		if ( Object.Prefab.IsSet() )
		{
			const FString& Path = Object.Prefab.GetValue().Path;
			CheckAsset( Report, Assets, Id, "the prefab", "プレハブ", Path );
			if ( !Path.IsEmpty() && !Path.EndsWith( ".gxworld", ESearchCase::IgnoreCase ) )
			{
				Report.Warning( EWorldIssueCode::BadPrefab, Id, "the prefab '" + Path + "' is not a .gxworld file", "プレハブ「" + Path + "」はワールドのファイル（.gxworld）ではありません" );
			}
			if ( !Path.IsEmpty() && Assets != nullptr )
			{
				// このオブジェクトの Prefab から先をたどる（ほかのオブジェクトの問題は、そのオブジェクトの検証で出る）
				TArray<FString> Stack;
				FString Chain;
				const EPrefabProblem Problem = FindPathProblem( Path, *Assets, NWorld::NormalizeAssetPath( WorldPath ), Stack, Chain );
				if ( Problem == EPrefabProblem::Loop )
				{
					Report.Error( EWorldIssueCode::BadPrefab, Id, "the prefab leads back to itself (" + Chain + "): it is not placed", "プレハブをたどると元に戻ります（" + Chain + "）。このプレハブは置きません" );
				}
				else if ( Problem == EPrefabProblem::TooDeep )
				{
					Report.Error( EWorldIssueCode::BadPrefab, Id, FString::Printf( "the prefab is nested deeper than %d levels (at '%s'): it is not placed", WorldMaxPrefabDepth, *Chain ), FString::Printf( "プレハブの入れ子が %d 段を超えています（「%s」）。このプレハブは置きません", WorldMaxPrefabDepth, *Chain ) );
				}
			}
		}

		// 編集メッシュ
		if ( Object.Mesh.IsSet() )
		{
			const FEditMesh& Mesh = Object.Mesh.GetValue();
			for ( const FEditMeshIssue& Issue : Mesh.Validate() )
			{
				if ( Issue.bError )
				{
					Report.Error( EWorldIssueCode::BadMesh, Id, "the mesh: " + Issue.Message, "メッシュ: " + Issue.JapaneseMessage );
				}
				else
				{
					Report.Warning( EWorldIssueCode::BadMesh, Id, "the mesh: " + Issue.Message, "メッシュ: " + Issue.JapaneseMessage );
				}
			}
			for ( const FEditMeshMaterial& Material : Mesh.Materials )
			{
				CheckOptionalAsset( Report, Assets, Id, "the mesh material's image", "メッシュのマテリアルの画像", Material.Texture );
				CheckOptionalAsset( Report, Assets, Id, "the mesh surface material", "メッシュのマテリアル", Material.MaterialAsset );
				if ( !Material.Effect.Material.bEnabled )
				{
					continue;
				}
				if ( Material.Effect.Material.bDissolve )
				{
					CheckOptionalAsset( Report, Assets, Id, "the mesh effect's mask image", "メッシュの材質効果のマスク画像", Material.Effect.Material.MaskTexture );
				}
				// 有効なmesh効果が参照するUV歪み設定。
				const FEffectUVDistortionDefinition& Distortion = Material.Effect.Material.Distortion;
				// 空の歪み曲線はこのMesh効果では強度0として扱う。
				bool bNeedsNoiseTexture = false;
				// 一つでも正の強度を持つキーがあれば歪み画像を使う。
				for ( const FEffectScalarCurve::FKey& Key : Distortion.Strength.Keys )
				{
					bNeedsNoiseTexture = bNeedsNoiseTexture || Key.Value > 0.0f;
				}
				if ( Distortion.bEnabled && bNeedsNoiseTexture )
				{
					CheckOptionalAsset( Report, Assets, Id, "the mesh effect's distortion image", "メッシュの材質効果のノイズ画像", Distortion.Texture );
				}
			}
		}

		// 当たり判定の形
		if ( Object.Collider.IsSet() )
		{
			const FWorldCollider& Collider = Object.Collider.GetValue();
			if ( Collider.bSimulatePhysics && ( Collider.bTrigger || Collider.Shape == EWorldColliderShape::Mesh ) )
			{
				Report.Error( EWorldIssueCode::BadCollider, Id, "物理で動かせるのは、トリガーではない箱・球・カプセルです。" );
			}
			if ( !IsFinite( Collider.Size ) || !IsFinite( Collider.Radius ) || !IsFinite( Collider.Height ) || !IsFinite( Collider.Offset ) )
			{
				Report.Error( EWorldIssueCode::NonFiniteValue, Id, "the collider has a value that is not a finite number", "コライダーに、数として扱えない値があります" );
			}
			else
			{
				switch ( Collider.Shape )
				{
				case EWorldColliderShape::Box:
					if ( Collider.Size.x <= 0.0f || Collider.Size.y <= 0.0f || Collider.Size.z <= 0.0f )
					{
						Report.Error( EWorldIssueCode::BadCollider, Id, "the box collider's size must be greater than 0 on every axis", "箱のコライダーの「サイズ」は、どの軸も 0 より大きくしてください" );
					}
					break;
				case EWorldColliderShape::Sphere:
					if ( Collider.Radius <= 0.0f )
					{
						Report.Error( EWorldIssueCode::BadCollider, Id, "the sphere collider's radius must be greater than 0", "球のコライダーの「半径」は 0 より大きくしてください" );
					}
					break;
				case EWorldColliderShape::Capsule:
					if ( Collider.Radius <= 0.0f )
					{
						Report.Error( EWorldIssueCode::BadCollider, Id, "the capsule collider's radius must be greater than 0", "カプセルのコライダーの「半径」は 0 より大きくしてください" );
					}
					else if ( Collider.Height < Collider.Radius * 2.0f )
					{
						Report.Error( EWorldIssueCode::BadCollider, Id, "the capsule collider's height must be at least twice its radius", "カプセルのコライダーの「高さ」は「半径」の 2 倍以上にしてください" );
					}
					break;
				case EWorldColliderShape::Mesh:
				{
					const FString MeshPath = NWorld::GetColliderMeshPath( Object );
					if ( NWorld::UsesEditMeshCollider( Object ) )
					{
						if ( Object.Mesh.GetValue().GetNumTriangles() == 0 )
						{
							Report.Warning( EWorldIssueCode::BadCollider, Id, "the mesh collider uses the object's Mesh component, which has no usable faces (nothing to collide with)", "コライダーに使うメッシュに面がないので、何にも当たりません" );
						}
					}
					else if ( MeshPath.IsEmpty() )
					{
						Report.Error( EWorldIssueCode::BadCollider, Id, "the mesh collider has no triangles to use: add a Mesh or Model component, or set the collider's Mesh file", "メッシュのコライダーに使う形がありません。メッシュかモデルを追加するか、コライダーのファイルを選んでください" );
					}
					else
					{
						CheckOptionalAsset( Report, Assets, Id, "the mesh collider's model", "メッシュの当たり判定に使うモデル", MeshPath );
					}
					if ( Collider.bTrigger )
					{
						Report.Warning( EWorldIssueCode::BadCollider, Id, "a trigger with a mesh shape only detects bodies that are moving (a body that comes to rest inside is reported as leaving), and not one that is completely inside: a box, sphere or capsule is safer", "メッシュの形のトリガーは、動いている物しか検知できません。中で止まった物は出たと見なし、完全に中にある物は見落とします。箱・球・カプセルのほうが確実です" );
					}
					break;
				}
				}
			}
		}
		else if ( Object.Collision == EWorldCollisionMode::On )
		{
			Report.Warning( EWorldIssueCode::CollisionWithoutCollider, Id, "Collision is set to On, but the object has no collider shape", "当たり判定が有効ですが、コライダーがありません" );
		}

		// 知らない部品
		for ( const FWorldRawComponent& Raw : Object.RawComponents )
		{
			if ( Raw.Type == "Camera" || Raw.Type == "PostProcessVolume" )
			{
				const EWorldIssueCode Code = Raw.Type == "Camera" ? EWorldIssueCode::BadCamera : EWorldIssueCode::BadPostProcessVolume; // 読めなかった部品を特定する。
				Report.Error( Code, Id, Raw.Type + " の設定を読み込めません。画面効果はオブジェクトで指定し、切り替えは真偽値、半幅は数値 3 個の配列、その他は有限の数値にしてください" );
				continue;
			}
			Report.Warning( EWorldIssueCode::UnsupportedComponent, Id, "the component '" + Raw.Type + "' is not supported by this version (it is kept as it is, and not placed)", "部品「" + Raw.Type + "」は、このバージョンでは使えません。内容は残しますが、置きません" );
		}
	}
}

TArray<FWorldIssue> NWorld::ValidateWorld( const FWorldDefinition& World, const IWorldAssetQuery* Assets, const FString& WorldPath )
{
	FReporter Report;

	if ( World.Version > WorldFormatVersion )
	{
		Report.Warning( EWorldIssueCode::NewerVersion, WorldNoId, FString::Printf( "the world is version %d, newer than this program's version %d", World.Version, WorldFormatVersion ), FString::Printf( "ワールドの形式のバージョン %d は、このエディターが扱えるバージョン %d より新しいものです", World.Version, WorldFormatVersion ) );
	}

	// Id
	int32 MaxId = 0;
	for ( int32 i = 0; i < World.Objects.Num(); ++i )
	{
		const FWorldObject& Object = World.Objects[i];
		if ( Object.Id <= WorldNoId )
		{
			Report.Error( EWorldIssueCode::InvalidId, WorldNoId, FString::Printf( "object #%d ('%s') has an invalid id (%d)", i, *Object.Name, Object.Id ), FString::Printf( "%d 番目のオブジェクト「%s」の番号 %d が正しくありません", i + 1, *Object.Name, Object.Id ) );
			continue;
		}
		MaxId = Object.Id > MaxId ? Object.Id : MaxId;
		for ( int32 j = 0; j < i; ++j )
		{
			if ( World.Objects[j].Id == Object.Id )
			{
				Report.Error( EWorldIssueCode::DuplicateId, Object.Id, FString::Printf( "the id %d is used by more than one object ('%s' and '%s')", Object.Id, *World.Objects[j].Name, *Object.Name ), FString::Printf( "番号 %d を、「%s」と「%s」の両方が使っています", Object.Id, *World.Objects[j].Name, *Object.Name ) );
				break;
			}
		}
	}
	if ( World.NextId <= MaxId )
	{
		Report.Warning( EWorldIssueCode::NextIdTooSmall, WorldNoId, FString::Printf( "NextId (%d) is not greater than the largest id in use (%d)", World.NextId, MaxId ), FString::Printf( "次に使う番号 %d が、使用中のいちばん大きい番号 %d 以下です", World.NextId, MaxId ) );
	}

	// タグ規則
	for ( int32 i = 0; i < World.Settings.CollisionRules.Num(); ++i )
	{
		const FWorldCollisionRule& Rule = World.Settings.CollisionRules[i];
		if ( Rule.Tag.TrimStartAndEnd().IsEmpty() )
		{
			Report.Error( EWorldIssueCode::EmptyRuleTag, WorldNoId, FString::Printf( "collision rule #%d has no tag", i ), FString::Printf( "当たり判定のルール %d にタグがありません", i + 1 ) );
			continue;
		}
		for ( int32 j = 0; j < i; ++j )
		{
			if ( World.Settings.CollisionRules[j].Tag == Rule.Tag )
			{
				Report.Warning( EWorldIssueCode::ShadowedRule, WorldNoId, FString::Printf( "collision rule #%d for the tag '%s' never applies (rule #%d comes first)", i, *Rule.Tag, j ), FString::Printf( "タグ「%s」のルール %d は使われません。先にあるルール %d が優先されます", *Rule.Tag, i + 1, j + 1 ) );
				break;
			}
		}
	}

	// 階層
	for ( const FWorldObject& Object : World.Objects )
	{
		if ( Object.Id <= WorldNoId || Object.Parent == WorldNoId )
		{
			continue;
		}
		if ( Object.Parent == Object.Id )
		{
			Report.Error( EWorldIssueCode::SelfParent, Object.Id, "the object is its own parent", "自分自身が親になっています" );
		}
		else if ( World.FindObject( Object.Parent ) == nullptr )
		{
			Report.Error( EWorldIssueCode::MissingParent, Object.Id, FString::Printf( "the parent #%d does not exist", Object.Parent ), FString::Printf( "親のオブジェクト #%d がありません", Object.Parent ) );
		}
	}
	const NWorld::FWorldSpawnOrder Order = NWorld::ComputeSpawnOrder( World, false );
	for ( const int32 Index : Order.Cyclic )
	{
		const FWorldObject& Object = World.Objects[Index];
		if ( Object.Parent == Object.Id )
		{
			continue;   // 自分が親のものは、上で報告した
		}
		Report.Error( EWorldIssueCode::ParentCycle, Object.Id, "this object is part of a loop of parents, or hangs below one", "親をたどると元に戻る、循環した親子関係に入っています" );
	}

	for ( const FWorldObject& Object : World.Objects )
	{
		if ( Object.Id <= WorldNoId )
		{
			continue;
		}
		CheckObject( Report, World, Object, Assets, WorldPath );
	}
	return Report.Issues;
}

bool NWorld::HasErrors( const TArray<FWorldIssue>& Issues )
{
	for ( const FWorldIssue& Issue : Issues )
	{
		if ( Issue.Severity == EWorldIssueSeverity::Error )
		{
			return true;
		}
	}
	return false;
}
