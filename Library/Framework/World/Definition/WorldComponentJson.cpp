#include "WorldDefinitionJson.h"

#include "Library/Core/Types/Numeric.h"
#include "Library/Core/Types/Utility.h"
#include "Library/Math/MathUtils.h"

namespace NWorldDefinitionJson
{
	//-------------------------------------------------------------------------
	//-------------------------------------------------------------------------
	// 部品
	//-------------------------------------------------------------------------
	NlohmannJson ModelToJson( const FWorldModel& Model )
	{
		NlohmannJson Json = NlohmannJson::object();
		Json["Path"] = Model.Path;
		if ( !Model.Animations.IsEmpty() )
		{
			Json["Animations"] = Model.Animations;
		}
		if ( !Model.Clip.IsEmpty() )
		{
			Json["Clip"] = Model.Clip;
		}
		if ( Model.Speed != 1.0f )
		{
			Json["Speed"] = NJson::Round4( Model.Speed );
		}
		if ( Model.bInvalidMaterialAssets )
		{
			Json["MaterialAssets"] = nullptr;
		}
		else if ( !Model.MaterialAssets.IsEmpty() )
		{
			auto& Slots = Json["MaterialAssets"]; // 欠けた番号を詰めると別の面に適用されるため、空の要素も残す。
			Slots = NlohmannJson::array();
			for ( const FString& Path : Model.MaterialAssets )
			{
				Slots.push_back( Path );
			}
		}
		if ( Model.MaterialEffect.IsSet() )
		{
			Json["MaterialEffect"] = Model.MaterialEffect.GetValue().ToJson();
		}
		return Json;
	}

	FWorldModel ModelFromJson( const NlohmannJson& Json )
	{
		FWorldModel Model;
		Model.Path = NJson::GetOr<FString>( Json, "Path", FString() );
		Model.Animations = NJson::GetOr<FString>( Json, "Animations", FString() );
		Model.Clip = NJson::GetOr<FString>( Json, "Clip", FString() );
		Model.Speed = NJson::GetOr<float32>( Json, "Speed", 1.0f );
		if ( Json.contains( "MaterialAssets" ) )
		{
			const auto& Slots = Json["MaterialAssets"]; // 要素は元の材質番号と同じ順に読む。
			Model.bInvalidMaterialAssets = !Slots.is_array();
			if ( Slots.is_array() )
			{
				for ( const auto& Path : Slots )
				{
					if ( !Path.is_string() )
					{
						Model.bInvalidMaterialAssets = true;
						break;
					}
					Model.MaterialAssets.Add( Path.get<FString>() );
				}
			}
		}
		if ( Json.contains( "MaterialEffect" ) )
		{
			// nullや配列も設定済みbindingとして残し、Validateへ渡す。
			FWorldModelMaterialEffect MaterialEffect;
			FWorldModelMaterialEffect::FromJson( Json["MaterialEffect"], MaterialEffect );
			Model.MaterialEffect = MoveTemp( MaterialEffect );
		}
		return Model;
	}

	NlohmannJson PrefabToJson( const FWorldPrefab& Prefab )
	{
		NlohmannJson Json = NlohmannJson::object();
		Json["Path"] = Prefab.Path;
		return Json;
	}

	FWorldPrefab PrefabFromJson( const NlohmannJson& Json )
	{
		FWorldPrefab Prefab;
		Prefab.Path = NJson::GetOr<FString>( Json, "Path", FString() );
		return Prefab;
	}

	NlohmannJson BillboardToJson( const FWorldBillboard& Board )
	{
		NlohmannJson Json = NlohmannJson::object();
		Json["Texture"] = Board.Texture;
		if ( Board.Size.x != 1.0f || Board.Size.y != 1.0f )
		{
			Json["Size"] = Vector2ToJson( Board.Size );
		}
		if ( Board.Pivot.x != 0.5f || Board.Pivot.y != 0.5f )
		{
			Json["Pivot"] = Vector2ToJson( Board.Pivot );
		}
		if ( Board.Mode != EWorldBillboardMode::Camera )
		{
			Json["Mode"] = ToString( Board.Mode );
		}
		const FColor32 White( 255, 255, 255, 255 );
		if ( Board.Tint.r != White.r || Board.Tint.g != White.g || Board.Tint.b != White.b || Board.Tint.a != White.a )
		{
			Json["Tint"] = NWorld::FormatColor( Board.Tint );
		}
		if ( Board.bUseRect )
		{
			Json["Rect"] = NlohmannJson::array( { Board.RectX, Board.RectY, Board.RectWidth, Board.RectHeight } );
		}
		if ( Board.bFlipX )
		{
			Json["FlipX"] = true;
		}
		if ( Board.bFlipY )
		{
			Json["FlipY"] = true;
		}
		return Json;
	}

	FWorldBillboard BillboardFromJson( const NlohmannJson& Json, TArray<FString>* Warnings, const FString& Where )
	{
		FWorldBillboard Board;
		Board.Texture = NJson::GetOr<FString>( Json, "Texture", FString() );
		Board.Size = ReadVector2( Json, "Size", Board.Size );
		Board.Pivot = ReadVector2( Json, "Pivot", Board.Pivot );
		if ( Json.contains( "Mode" ) )
		{
			const FString Text = NJson::GetOr<FString>( Json, "Mode", FString() );
			if ( !TryParse( Text, Board.Mode ) )
			{
				Warn( Warnings, Where + ": unknown billboard mode '" + Text + "' (using Camera)" );
			}
		}
		if ( Json.contains( "Tint" ) )
		{
			const FString Text = NJson::GetOr<FString>( Json, "Tint", FString() );
			if ( !NWorld::TryParseColor( Text, Board.Tint ) )
			{
				Warn( Warnings, Where + ": bad tint color '" + Text + "' (using white)" );
			}
		}
		if ( Json.contains( "Rect" ) && IsNumberArray( Json["Rect"], 4 ) )
		{
			Board.bUseRect = true;
			Board.RectX = Json["Rect"][0].get<int32>();
			Board.RectY = Json["Rect"][1].get<int32>();
			Board.RectWidth = Json["Rect"][2].get<int32>();
			Board.RectHeight = Json["Rect"][3].get<int32>();
		}
		Board.bFlipX = NJson::GetOr<bool>( Json, "FlipX", false );
		Board.bFlipY = NJson::GetOr<bool>( Json, "FlipY", false );
		return Board;
	}

	namespace
	{
		// ファイルの項目名と共通設定の対応を、カメラと領域の両方で使う。
		template<typename T>
		struct TPostProcessField
		{
			const char* Key; // ファイルの項目名。
			T FWorldPostProcessSettings::*Member; // 共通設定の保存先。
		};

		// 上書きの有無と設定値は独立して保持する。
		constexpr TPostProcessField<bool> PostProcessFlags[] = { { "OverrideExposure", &FWorldPostProcessSettings::bOverrideExposure }, { "OverrideVignette", &FWorldPostProcessSettings::bOverrideVignette }, { "OverrideDesaturation", &FWorldPostProcessSettings::bOverrideDesaturation }, { "OverrideBloomIntensity", &FWorldPostProcessSettings::bOverrideBloomIntensity }, { "OverrideBloomThreshold", &FWorldPostProcessSettings::bOverrideBloomThreshold }, { "OverrideAutoExposure", &FWorldPostProcessSettings::bOverrideAutoExposure }, { "AutoExposure", &FWorldPostProcessSettings::bAutoExposure }, { "HistogramExposure", &FWorldPostProcessSettings::bHistogramExposure }, { "OverrideAutoMinEv", &FWorldPostProcessSettings::bOverrideAutoMinEv }, { "OverrideAutoMaxEv", &FWorldPostProcessSettings::bOverrideAutoMaxEv }, { "OverrideAutoKey", &FWorldPostProcessSettings::bOverrideAutoKey }, { "OverrideAutoSpeed", &FWorldPostProcessSettings::bOverrideAutoSpeed }, { "OverrideAutoLowPercent", &FWorldPostProcessSettings::bOverrideAutoLowPercent }, { "OverrideAutoHighPercent", &FWorldPostProcessSettings::bOverrideAutoHighPercent }, { "OverrideAutoSpeedUp", &FWorldPostProcessSettings::bOverrideAutoSpeedUp }, { "OverrideAutoSpeedDown", &FWorldPostProcessSettings::bOverrideAutoSpeedDown }, { "OverrideMeteringMask", &FWorldPostProcessSettings::bOverrideMeteringMask } };
		// 共通の混合比と個々の効果の値。未指定の項目は構造体の既定値を使う。
		constexpr TPostProcessField<float32> PostProcessNumbers[] = { { "BlendWeight", &FWorldPostProcessSettings::BlendWeight }, { "ExposureEV", &FWorldPostProcessSettings::ExposureEV }, { "Vignette", &FWorldPostProcessSettings::Vignette }, { "Desaturation", &FWorldPostProcessSettings::Desaturation }, { "BloomIntensity", &FWorldPostProcessSettings::BloomIntensity }, { "BloomThreshold", &FWorldPostProcessSettings::BloomThreshold }, { "AutoMinEv", &FWorldPostProcessSettings::AutoMinEv }, { "AutoMaxEv", &FWorldPostProcessSettings::AutoMaxEv }, { "AutoKey", &FWorldPostProcessSettings::AutoKey }, { "AutoSpeed", &FWorldPostProcessSettings::AutoSpeed }, { "AutoLowPercent", &FWorldPostProcessSettings::AutoLowPercent }, { "AutoHighPercent", &FWorldPostProcessSettings::AutoHighPercent }, { "AutoSpeedUp", &FWorldPostProcessSettings::AutoSpeedUp }, { "AutoSpeedDown", &FWorldPostProcessSettings::AutoSpeedDown } };

		// 省略は既定値のまま残し、数値や文字列から真偽値には変換しない。
		bool ReadFlag( const NlohmannJson& Json, const char* Key, bool& InOutValue )
		{
			if ( const auto It = Json.find( Key ); It != Json.end() )
			{
				if ( !It->is_boolean() )
				{
					return false;
				}
				InOutValue = It->get<bool>();
			}
			return true;
		}

		// 型違いと単精度で表せない数値は元の JSON を保持する。各項目の範囲はワールドの検証で調べる。
		bool ReadNumber( const NlohmannJson& Json, const char* Key, float32& InOutValue )
		{
			if ( const auto It = Json.find( Key ); It != Json.end() )
			{
				if ( !It->is_number() )
				{
					return false;
				}
				const float64 Value = It->get<float64>(); // 単精度に変換する前の値。
				if ( !NMath::IsFinite( Value ) || NMath::Abs( Value ) > TNumericLimits<float32>::Max() )
				{
					return false;
				}
				InOutValue = static_cast<float32>( Value );
				if ( InOutValue == 0.0f && Value != 0.0 )
				{
					return false;
				}
			}
			return true;
		}

		// 左上から行ごとに並べた重みを読む。個数、型、範囲が違う場合は元の部品を残せるよう失敗を返す。
		bool ReadMeteringMask( const NlohmannJson& Json, FSceneMeteringMask& Mask )
		{
			const auto It = Json.find( "MeteringMask" ); // 既存ワールドでは項目を省略できる。
			if ( It == Json.end() )
			{
				return true;
			}
			constexpr int32 Size = FSceneMeteringMask::Size; // 1 行に含まれる重みの数。
			if ( !It->is_array() || It->size() != Size * Size )
			{
				return false;
			}
			for ( int32 Index = 0; Index < Size * Size; ++Index )
			{
				const auto& Value = ( *It )[Index]; // 負数や大きすぎる整数を 1 バイトへ丸めない。
				if ( !Value.is_number_integer() || Value < 0 || Value > 255 )
				{
					return false;
				}
				Mask.SetWeight( Index % Size, Index / Size, Value.get<uint8>() );
			}
			return true;
		}

		// 既定値と異なる項目だけを保存する。上書きを外した数値も保持する。
		NlohmannJson PostProcessToJson( const FWorldPostProcessSettings& Settings )
		{
			const FWorldPostProcessSettings Default; // 保存と読み込みで共通の初期値。
			NlohmannJson Json = NlohmannJson::object(); // 領域では同じ階層に箱の設定を追記する。
			for ( const auto& Field : PostProcessFlags )
			{
				if ( Settings.*Field.Member != Default.*Field.Member )
				{
					Json[Field.Key] = Settings.*Field.Member;
				}
			}
			for ( const auto& Field : PostProcessNumbers )
			{
				if ( Settings.*Field.Member != Default.*Field.Member )
				{
					Json[Field.Key] = Settings.*Field.Member;
				}
			}
			if ( !Settings.MeteringMask.IsWhite() )
			{
				constexpr int32 Size = FSceneMeteringMask::Size; // 格納形式に依存せず画面の行順で保存する。
				auto& Weights = Json["MeteringMask"]; // 上書きを外したマスクも次の編集時に復元する。
				Weights = NlohmannJson::array();
				for ( int32 Index = 0; Index < Size * Size; ++Index )
				{
					Weights.push_back( Settings.MeteringMask.GetWeight( Index % Size, Index / Size ) );
				}
			}
			return Json;
		}

		// 型が合わなければ呼び出し元で部品全体の JSON を保持する。
		bool ReadPostProcess( const NlohmannJson& Json, FWorldPostProcessSettings& Settings )
		{
			if ( !Json.is_object() )
			{
				return false;
			}
			for ( const auto& Field : PostProcessFlags )
			{
				if ( !ReadFlag( Json, Field.Key, Settings.*Field.Member ) )
				{
					return false;
				}
			}
			for ( const auto& Field : PostProcessNumbers )
			{
				if ( !ReadNumber( Json, Field.Key, Settings.*Field.Member ) )
				{
					return false;
				}
			}
			return ReadMeteringMask( Json, Settings.MeteringMask );
		}
	}

	NlohmannJson CameraToJson( const FWorldCamera& Camera )
	{
		NlohmannJson Json = NlohmannJson::object(); // 親との相対姿勢は配置物の設定を使う。
		Json["FieldOfViewY"] = NMath::ToDegrees( Camera.FovY );
		Json["Near"] = Camera.Near;
		Json["Far"] = Camera.Far;
		Json["AutoActivate"] = Camera.bAutoActivate;
		NlohmannJson PostProcess = PostProcessToJson( Camera.PostProcess ); // 空なら従来のカメラと同じ書式を保つ。
		if ( !PostProcess.empty() )
		{
			Json["PostProcess"] = MoveTemp( PostProcess );
		}
		return Json;
	}

	TOptional<FWorldCamera> CameraFromJson( const NlohmannJson& Json )
	{
		FWorldCamera Camera; // 省略した項目だけ既定値で補う。
		if ( !Json.is_object() || !ReadFlag( Json, "AutoActivate", Camera.bAutoActivate ) || !ReadNumber( Json, "Near", Camera.Near ) || !ReadNumber( Json, "Far", Camera.Far ) )
		{
			return NullOpt;
		}
		if ( Json.contains( "FieldOfViewY" ) )
		{
			float32 Degrees = 0.0f; // ファイルは詳細パネルと同じ度数で保存する。
			if ( !ReadNumber( Json, "FieldOfViewY", Degrees ) )
			{
				return NullOpt;
			}
			Camera.FovY = NMath::ToRadians( Degrees );
		}
		if ( Json.contains( "PostProcess" ) && !ReadPostProcess( Json["PostProcess"], Camera.PostProcess ) )
		{
			return NullOpt;
		}
		return Camera;
	}

	NlohmannJson PostProcessVolumeToJson( const FWorldPostProcessVolume& Volume )
	{
		const FWorldPostProcessVolume Default; // 既定値を省いても空の部品は残す。
		NlohmannJson Json = PostProcessToJson( Volume ); // 従来どおり画面効果は領域の直下へ置く。
		if ( Volume.bEnabled != Default.bEnabled )
		{
			Json["Enabled"] = Volume.bEnabled;
		}
		if ( Volume.bUnbound != Default.bUnbound )
		{
			Json["Unbound"] = Volume.bUnbound;
		}
		if ( Volume.Priority != Default.Priority )
		{
			Json["Priority"] = Volume.Priority;
		}
		if ( Volume.BlendRadius != Default.BlendRadius )
		{
			Json["BlendRadius"] = Volume.BlendRadius;
		}
		if ( !IsNearlyEqual( Volume.HalfExtent, Default.HalfExtent ) )
		{
			// 小さな箱の半幅を保存時の丸めでゼロにしない。
			Json["HalfExtent"] = NlohmannJson::array( { Volume.HalfExtent.x, Volume.HalfExtent.y, Volume.HalfExtent.z } );
		}
		return Json;
	}

	TOptional<FWorldPostProcessVolume> PostProcessVolumeFromJson( const NlohmannJson& Json )
	{
		FWorldPostProcessVolume Volume; // 省略された項目だけ既定値を残す。
		if ( !ReadPostProcess( Json, Volume ) || !ReadFlag( Json, "Enabled", Volume.bEnabled ) || !ReadFlag( Json, "Unbound", Volume.bUnbound ) || !ReadNumber( Json, "Priority", Volume.Priority ) || !ReadNumber( Json, "BlendRadius", Volume.BlendRadius ) )
		{
			return NullOpt;
		}
		if ( Json.contains( "HalfExtent" ) )
		{
			if ( !IsNumberArray( Json["HalfExtent"], 3 ) )
			{
				return NullOpt;
			}
			Volume.HalfExtent = NJson::ReadVector3( Json, "HalfExtent", FVector3::Zero );
		}
		return Volume;
	}

	NlohmannJson SoundToJson( const FWorldSound& Sound )
	{
		const FWorldSound Default;
		NlohmannJson Json = NlohmannJson::object();
		Json["Path"] = Sound.Path;
		if ( Sound.Bus != Default.Bus )
		{
			Json["Bus"] = Sound.Bus;
		}
		if ( Sound.Volume != Default.Volume )
		{
			Json["Volume"] = NJson::Round4( Sound.Volume );
		}
		if ( Sound.Pitch != Default.Pitch )
		{
			Json["Pitch"] = NJson::Round4( Sound.Pitch );
		}
		if ( Sound.bLoop != Default.bLoop )
		{
			Json["Loop"] = Sound.bLoop;
		}
		if ( Sound.bAutoPlay != Default.bAutoPlay )
		{
			Json["AutoPlay"] = Sound.bAutoPlay;
		}
		if ( Sound.MinDistance != Default.MinDistance )
		{
			Json["MinDistance"] = NJson::Round4( Sound.MinDistance );
		}
		if ( Sound.MaxDistance != Default.MaxDistance )
		{
			Json["MaxDistance"] = NJson::Round4( Sound.MaxDistance );
		}
		return Json;
	}

	NlohmannJson EffectToJson( const FWorldEffect& Effect )
	{
		const FWorldEffect Default;
		NlohmannJson Json = NlohmannJson::object();
		Json["Path"] = Effect.Path;
		if ( Effect.bAutoPlay != Default.bAutoPlay )
		{
			Json["AutoPlay"] = Effect.bAutoPlay;
		}
		if ( Effect.Scale != Default.Scale )
		{
			Json["Scale"] = NJson::Round4( Effect.Scale );
		}
		if ( Effect.Speed != Default.Speed )
		{
			Json["Speed"] = NJson::Round4( Effect.Speed );
		}
		if ( Effect.Seed != Default.Seed )
		{
			Json["Seed"] = Effect.Seed;
		}
		if ( Effect.Loop >= 0 )
		{
			Json["Loop"] = Effect.Loop != 0;
		}
		if ( Effect.Target != WorldNoId )
		{
			Json["Target"] = Effect.Target;
		}
		if ( Effect.TargetOffset != FVector3::Zero )
		{
			Json["TargetOffset"] = NJson::ToJson( Effect.TargetOffset );
		}
		return Json;
	}

	FWorldEffect EffectFromJson( const NlohmannJson& Json )
	{
		FWorldEffect Effect;
		Effect.Path = NJson::GetOr<FString>( Json, "Path", FString() );
		Effect.bAutoPlay = NJson::GetOr<bool>( Json, "AutoPlay", Effect.bAutoPlay );
		Effect.Scale = NJson::GetOr<float32>( Json, "Scale", Effect.Scale );
		Effect.Speed = NJson::GetOr<float32>( Json, "Speed", Effect.Speed );
		Effect.Seed = NJson::GetOr<int32>( Json, "Seed", Effect.Seed );
		if ( Json.contains( "Loop" ) && Json["Loop"].is_boolean() )
		{
			Effect.Loop = Json["Loop"].get<bool>() ? 1 : 0;
		}
		if ( Json.contains( "Target" ) )
		{
			const NlohmannJson& Target = Json["Target"];
			if ( Target.is_number_unsigned() )
			{
				Effect.Target = Target.get<uint64>() <= static_cast<uint64>( TNumericLimits<int32>::Max() ) ? static_cast<int32>( Target.get<uint64>() ) : -1;
			}
			else if ( Target.is_number_integer() && Target.get<int64>() >= TNumericLimits<int32>::Min() && Target.get<int64>() <= TNumericLimits<int32>::Max() )
			{
				Effect.Target = static_cast<int32>( Target.get<int64>() );
			}
			else
			{
				Effect.Target = -1;
			}
		}
		if ( Json.contains( "TargetOffset" ) )
		{
			const NlohmannJson& Offset = Json["TargetOffset"];
			if ( Offset.is_array() && Offset.size() == 3 && Offset[0].is_number() && Offset[1].is_number() && Offset[2].is_number() )
			{
				Effect.TargetOffset = FVector3( Offset[0].get<float32>(), Offset[1].get<float32>(), Offset[2].get<float32>() );
			}
			else
			{
				Effect.TargetOffset = FVector3( TNumericLimits<float32>::QuietNaN(), 0.0f, 0.0f );
			}
		}
		return Effect;
	}

	FWorldSound SoundFromJson( const NlohmannJson& Json )
	{
		FWorldSound Sound;
		Sound.Path = NJson::GetOr<FString>( Json, "Path", FString() );
		Sound.Bus = NJson::GetOr<FString>( Json, "Bus", Sound.Bus );
		Sound.Volume = NJson::GetOr<float32>( Json, "Volume", Sound.Volume );
		Sound.Pitch = NJson::GetOr<float32>( Json, "Pitch", Sound.Pitch );
		Sound.bLoop = NJson::GetOr<bool>( Json, "Loop", Sound.bLoop );
		Sound.bAutoPlay = NJson::GetOr<bool>( Json, "AutoPlay", Sound.bAutoPlay );
		Sound.MinDistance = NJson::GetOr<float32>( Json, "MinDistance", Sound.MinDistance );
		Sound.MaxDistance = NJson::GetOr<float32>( Json, "MaxDistance", Sound.MaxDistance );
		return Sound;
	}

	NlohmannJson ColliderToJson( const FWorldCollider& Collider )
	{
		const FWorldCollider Default;
		NlohmannJson Json = NlohmannJson::object();
		Json["Shape"] = ToString( Collider.Shape );
		// 使う項目だけ書く（形に関係のない項目は、既定値のまま）
		if ( Collider.Shape == EWorldColliderShape::Box )
		{
			Json["Size"] = NJson::ToJson( Collider.Size );
		}
		else if ( Collider.Shape != EWorldColliderShape::Mesh )
		{
			Json["Radius"] = NJson::Round4( Collider.Radius );
		}
		if ( Collider.Shape == EWorldColliderShape::Capsule )
		{
			Json["Height"] = NJson::Round4( Collider.Height );
		}
		if ( Collider.Shape == EWorldColliderShape::Mesh && !Collider.Mesh.IsEmpty() )
		{
			Json["Mesh"] = Collider.Mesh;
		}
		if ( Collider.Shape != EWorldColliderShape::Mesh && !IsNearlyEqual( Collider.Offset, Default.Offset ) )
		{
			Json["Offset"] = NJson::ToJson( Collider.Offset );
		}
		if ( Collider.bTrigger )
		{
			Json["Trigger"] = true;
		}
		if ( Collider.bSimulatePhysics )
		{
			Json["SimulatePhysics"] = true;
		}
		if ( Collider.bContinuousCollision )
		{
			Json["ContinuousCollision"] = true;
		}
		return Json;
	}

	FWorldCollider ColliderFromJson( const NlohmannJson& Json, TArray<FString>* Warnings, const FString& Where )
	{
		FWorldCollider Collider;
		if ( Json.contains( "Shape" ) )
		{
			const FString Text = NJson::GetOr<FString>( Json, "Shape", FString() );
			if ( !TryParse( Text, Collider.Shape ) )
			{
				Warn( Warnings, Where + ": unknown collider shape '" + Text + "' (using Box)" );
			}
		}
		Collider.Size = NJson::ReadVector3( Json, "Size", Collider.Size );
		Collider.Radius = NJson::GetOr<float32>( Json, "Radius", Collider.Radius );
		Collider.Height = NJson::GetOr<float32>( Json, "Height", Collider.Height );
		Collider.Offset = NJson::ReadVector3( Json, "Offset", Collider.Offset );
		Collider.Mesh = NJson::GetOr<FString>( Json, "Mesh", FString() );
		Collider.bTrigger = NJson::GetOr<bool>( Json, "Trigger", false );
		Collider.bSimulatePhysics = NJson::GetOr<bool>( Json, "SimulatePhysics", false );
		Collider.bContinuousCollision = NJson::GetOr<bool>( Json, "ContinuousCollision", false );
		return Collider;
	}
}
