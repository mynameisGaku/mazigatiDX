// SPDX-License-Identifier: MIT
#include "WorldPlaySnapshot.h"

#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/World/Definition/WorldValidate.h"
#include "Library/Json/JsonHelpers.h"

FString FWorldPlaySnapshot::Encode( const FWorldDefinition& World, const FString& Path, const FCamera& View )
{
	if ( !View.IsValid() || View.Projection != ECameraProjection::Perspective || NWorld::HasErrors( NWorld::ValidateWorld( World, nullptr, Path ) ) )
	{
		return {};
	}
	NlohmannJson Data = NlohmannJson::object(); // 通常のワールドの形式に再生専用の項目を混ぜない。
	Data["Version"] = 1;
	Data["Path"] = Path;
	Data["World"] = World.ToJson();
	auto& CameraData = Data["View"]; // 視点は編集用ファイルの小数桁に丸めず、開いたときの向きを保つ。
	CameraData["Position"] = { View.Position.x, View.Position.y, View.Position.z };
	CameraData["Target"] = { View.Target.x, View.Target.y, View.Target.z };
	CameraData["Up"] = { View.Up.x, View.Up.y, View.Up.z };
	CameraData["FovY"] = View.FovY;
	CameraData["Near"] = View.Near;
	CameraData["Far"] = View.Far;
	CameraData["Stretch"] = View.HorizontalStretch;
	CameraData["OffsetX"] = View.ScreenOffset.x;
	CameraData["OffsetY"] = View.ScreenOffset.y;
	return NJson::FromJsonString( Data.dump() );
}

bool FWorldPlaySnapshot::Decode( const FString& Text )
{
	const auto Data = NlohmannJson::parse( *Text, nullptr, false ); // 古い形式や途中で切れた入力から再生しない。
	if ( !Data.is_object() || !Data.contains( "Version" ) || Data["Version"] != 1 || !Data.contains( "Path" ) || !Data["Path"].is_string() || !Data.contains( "World" ) || !Data["World"].contains( "Objects" ) || !Data["World"]["Objects"].is_array() || !Data.contains( "View" ) )
	{
		return false;
	}
	const auto& View = Data["View"]; // 欠落や型違いを既定のカメラに置き換えず、最後にまとめて検証する。
	constexpr float32 Invalid = TNumericLimits<float32>::QuietNaN(); // 非有限値はカメラの検査で拒否する。
	const FVector3 InvalidVector( Invalid, Invalid, Invalid ); // 読めない視点と正しい原点を区別する。
	FWorldPlaySnapshot Next; // すべての確認が完了するまで現在の定義を変更しない。
	Next.Camera.Position = NJson::ReadVector3( View, "Position", InvalidVector );
	Next.Camera.Target = NJson::ReadVector3( View, "Target", InvalidVector );
	Next.Camera.Up = NJson::ReadVector3( View, "Up", InvalidVector );
	Next.Camera.FovY = NJson::GetOr<float32>( View, "FovY", Invalid );
	Next.Camera.Near = NJson::GetOr<float32>( View, "Near", Invalid );
	Next.Camera.Far = NJson::GetOr<float32>( View, "Far", Invalid );
	Next.Camera.HorizontalStretch = NJson::GetOr<float32>( View, "Stretch", Invalid );
	Next.Camera.ScreenOffset.x = NJson::GetOr<float32>( View, "OffsetX", Invalid );
	Next.Camera.ScreenOffset.y = NJson::GetOr<float32>( View, "OffsetY", Invalid );
	Next.WorldPath = Data["Path"].get<FString>();
	Next.Definition = MakeShared<FWorldDefinition>();
	if ( !Next.Camera.IsValid() || !FWorldDefinition::FromJson( Data["World"], *Next.Definition ) || NWorld::HasErrors( NWorld::ValidateWorld( *Next.Definition, nullptr, Next.WorldPath ) ) )
	{
		return false;
	}
	*this = MoveTemp( Next );
	return true;
}
