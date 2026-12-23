#include "EditorCommon.h"
#include "Library/DebugUI/Common/EditorLog.h"
#include "Library/DebugUI/Common/EditorCulture.h"

#include "Library/Core/Types/CString.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Platform/System/FileSystem.h"

DEFINE_LOG_CATEGORY( LogEditorUI )

bool NDebugUI::InputString( const char* Label, FString& Value, ImGuiInputTextFlags Flags )
{
	return InputStringWithHint( Label, nullptr, Value, Flags );
}

bool NDebugUI::SaveAsButton( const char* Label, const FString& Path, const char* Extension, const FString& CurrentPath )
{
	FString Target = Path.TrimStartAndEnd().Replace( "\\", "/" ); // 各エディターの保存処理と同じ形に揃える。
	if ( !Target.IsEmpty() && !Target.EndsWith( Extension, ESearchCase::IgnoreCase ) )
	{
		Target += Extension;
	}
	ImGuiStorage* Storage = ImGui::GetStateStorage(); // ダイアログごとに、警告を出した保存先を覚える。
	const ImGuiID Key = ImGui::GetID( "SaveAsWarning" );
	const int32 TargetHash = static_cast<int32>( ImGui::GetID( *Target ) );
	if ( ImGui::IsWindowAppearing() )
	{
		Storage->SetInt( Key, 0 ); // 前に開いたときの警告は引き継がない。
	}
	if ( Storage->GetInt( Key, 0 ) != TargetHash )
	{
		if ( !ImGui::Button( Label ) )
		{
			return false;
		}
		const CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
		const bool bAbsolute = Target.Contains( ":" ) || Target.StartsWith( "/" );
		const FString Full = bAbsolute || Assets == nullptr ? Target : Assets->GetRootDirectory() / Target;
		if ( Target.Equals( CurrentPath.Replace( "\\", "/" ), ESearchCase::IgnoreCase ) || !NFileSystem::FileExists( Full ) )
		{
			return true;
		}
		Storage->SetInt( Key, TargetHash );
		return false;
	}
	ImGui::TextColored( ImVec4( 1.0f, 0.75f, 0.35f, 1.0f ), "%s", NEditorCulture::Text( "同じ名前のファイルがあります。置き換えると元の内容は失われます。", "This file already exists. Replacing it discards its contents." ) );
	return ImGui::Button( NEditorCulture::Text( "置き換える", "Replace" ) );
}

bool NDebugUI::InputStringWithHint( const char* Label, const char* Hint, FString& Value, ImGuiInputTextFlags Flags )
{
	char Buffer[512];
	strncpy_s( Buffer, sizeof( Buffer ), *Value, _TRUNCATE );

	const bool bChanged = Hint != nullptr ? ImGui::InputTextWithHint( Label, Hint, Buffer, sizeof( Buffer ), Flags ) : ImGui::InputText( Label, Buffer, sizeof( Buffer ), Flags );
	if ( bChanged )
	{
		Value = Buffer;
	}
	return bChanged;
}

bool NDebugUI::FileCombo( const char* Label, FString& Selected, const TArray<FString>& Files, const char* NoneText, bool bAllowNone, bool bMultipleValues )
{
	bool bChanged = false;
	const char* Preview = bMultipleValues ? NEditorCulture::Text( "複数の値", "Multiple Values" ) : ( Selected.IsEmpty() ? NoneText : *Selected ); // 表示用の文言をパスとして扱わない。
	if ( ImGui::BeginCombo( Label, Preview ) )
	{
		static char Filter[128] = {};
		ImGui::SetNextItemWidth( -FLT_MIN );
		if ( ImGui::IsWindowAppearing() )
		{
			Filter[0] = '\0';
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::InputTextWithHint( "##Filter", NEditorCulture::Text( "検索", "Search" ), Filter, sizeof( Filter ) );
		const FString FilterText = Filter;
		if ( bAllowNone && FilterText.IsEmpty() && ImGui::Selectable( NoneText, !bMultipleValues && Selected.IsEmpty() ) )
		{
			Selected.Empty();
			bChanged = true;
		}

		if ( Files.IsEmpty() )
		{
			ImGui::TextDisabled( "%s", NEditorCulture::Text( "候補なし", "No assets" ) );
		}
		for ( const FString& File : Files )
		{
			if ( !FilterText.IsEmpty() && !File.Contains( FilterText, ESearchCase::IgnoreCase ) )
			{
				continue;
			}
			const bool bIsSelected = !bMultipleValues && File == Selected;
			if ( ImGui::Selectable( UI_TEXT( File ), bIsSelected ) )
			{
				Selected = File;
				bChanged = true;
			}
			if ( bIsSelected )
			{
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}
	return bChanged;
}

void NDebugUI::ImageRect( ImTextureID Texture, int32 TextureWidth, int32 TextureHeight, int32 X, int32 Y, int32 Width, int32 Height, const ImVec2& Size, bool bNearest )
{
	if ( Texture == 0 || TextureWidth <= 0 || TextureHeight <= 0 )
	{
		ImGui::Dummy( Size );
		return;
	}
	const ImVec2 Min = ImGui::GetCursorScreenPos();
	ImDrawList* DrawList = ImGui::GetWindowDrawList();
	const ImVec2 Uv0( static_cast<float>( X ) / static_cast<float>( TextureWidth ), static_cast<float>( Y ) / static_cast<float>( TextureHeight ) );
	const ImVec2 Uv1( static_cast<float>( X + Width ) / static_cast<float>( TextureWidth ), static_cast<float>( Y + Height ) / static_cast<float>( TextureHeight ) );
	if ( bNearest )
	{
		BeginNearest( DrawList );
	}
	DrawList->AddImage( Texture, Min, ImVec2( Min.x + Size.x, Min.y + Size.y ), Uv0, Uv1 );
	if ( bNearest )
	{
		EndNearest( DrawList );
	}
	ImGui::Dummy( Size );
}

void NDebugUI::DrawChecker( ImDrawList* DrawList, const ImVec2& Min, const ImVec2& Max, float CellSize )
{
	DrawList->AddRectFilled( Min, Max, IM_COL32( 70, 70, 74, 255 ) );
	const ImU32 Light = IM_COL32( 96, 96, 100, 255 );
	int Row = 0;
	for ( float Y = Min.y; Y < Max.y; Y += CellSize, ++Row )
	{
		int Column = Row;
		for ( float X = Min.x; X < Max.x; X += CellSize, ++Column )
		{
			if ( ( Column & 1 ) == 0 )
			{
				continue;
			}
			DrawList->AddRectFilled( ImVec2( X, Y ), ImVec2( X + CellSize < Max.x ? X + CellSize : Max.x, Y + CellSize < Max.y ? Y + CellSize : Max.y ), Light );
		}
	}
}

void NDebugUI::DrawVisibilityIcon( ImDrawList& DrawList, const ImVec2& Center, bool bVisible, ImU32 Color )
{
	DrawList.AddEllipse( Center, ImVec2( 5.5f, 3.5f ), Color, 0.0f, 16, 1.15f );
	DrawList.AddCircleFilled( Center, 1.8f, Color, 10 );
	if ( !bVisible )
	{
		DrawList.AddLine( ImVec2( Center.x - 5.0f, Center.y + 5.0f ), ImVec2( Center.x + 5.0f, Center.y - 5.0f ), Color, 1.5f );
	}
}

void NDebugUI::PushWarningColor()
{
	ImGui::PushStyleColor( ImGuiCol_Text, IM_COL32( 255, 200, 90, 255 ) );
}

void NDebugUI::PopWarningColor()
{
	ImGui::PopStyleColor();
}

FString NDebugUI::FormatSeconds( float32 Seconds )
{
	return FString::Printf( "%.3f s", Seconds );
}

FString NDebugUI::FormatBytes( int64 Bytes )
{
	const double Value = static_cast<double>( Bytes );
	if ( Value >= 1024.0 * 1024.0 * 1024.0 )
	{
		return FString::Printf( "%.2f GB", Value / ( 1024.0 * 1024.0 * 1024.0 ) );
	}
	if ( Value >= 1024.0 * 1024.0 )
	{
		return FString::Printf( "%.2f MB", Value / ( 1024.0 * 1024.0 ) );
	}
	if ( Value >= 1024.0 )
	{
		return FString::Printf( "%.1f KB", Value / 1024.0 );
	}
	return FString::Printf( "%lld B", static_cast<long long>( Bytes ) );
}
