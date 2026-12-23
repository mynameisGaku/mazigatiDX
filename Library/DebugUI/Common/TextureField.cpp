// SPDX-License-Identifier: MIT
#include "TextureField.h"

#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/DebugUI/Common/ImGuiTexture.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Platform/System/FileSystem.h"

namespace
{
	constexpr float32 RowThumbnailSize = 32.0f;
	constexpr double RetrySeconds = 2.0; // 見つからない画像を探し直す間隔。
	constexpr double KeepSeconds = 3.0;  // 見せなくなった画像を持ち続ける時間。

	const TArray<FString>& GetTextureExtensions()
	{
		static const TArray<FString> Extensions = { ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".dds" };
		return Extensions;
	}

	struct FThumbnail
	{
		FString Path;
		TSharedPtr<CTexture> Texture; // 見つからない・読めない画像は空。
		double LastTryTime = -100.0;
		double LastUseTime = 0.0;
	};

	// 探している間に配列が伸びても、受け取った側の参照が無効にならないように、1 つずつ別に持つ
	TArray<TSharedPtr<FThumbnail>> GThumbnails;
	int32 GLastLoadFrame = -1;

	// まだ読み込んでいなければ nullptr。一覧を動かしても止まらないように、読み込みは 1 フレームに 1 枚まで
	TSharedPtr<FThumbnail> FindThumbnail( const FString& Path )
	{
		TSharedPtr<FThumbnail> Found;
		for ( const TSharedPtr<FThumbnail>& Thumbnail : GThumbnails )
		{
			if ( Thumbnail->Path == Path )
			{
				Found = Thumbnail;
				break;
			}
		}
		const double Now = ImGui::GetTime();
		const bool bWantsLoad = !Found || ( !Found->Texture && Now - Found->LastTryTime > RetrySeconds );
		CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
		if ( bWantsLoad && Assets != nullptr && GLastLoadFrame != ImGui::GetFrameCount() )
		{
			GLastLoadFrame = ImGui::GetFrameCount();
			if ( !Found )
			{
				Found = MakeShared<FThumbnail>();
				Found->Path = Path;
				GThumbnails.Add( Found );
			}
			Found->LastTryTime = Now;
			// 無いファイルを読むと毎回ログに残るので、先に調べる
			if ( Assets->ResolvePath( Path ).IsSet() )
			{
				Found->Texture = Assets->LoadTexture( Path );
			}
		}
		if ( Found )
		{
			Found->LastUseTime = Now;
		}
		return Found;
	}

	bool IsUsable( const TSharedPtr<FThumbnail>& Thumbnail )
	{
		return Thumbnail && Thumbnail->Texture && Thumbnail->Texture->GetHandle() >= 0 && Thumbnail->Texture->GetWidth() > 0 && Thumbnail->Texture->GetHeight() > 0;
	}

	// 縦横の比を保って、正方形の中に描く
	void DrawThumbnail( const TSharedPtr<FThumbnail>& Thumbnail, float32 Size )
	{
		const ImVec2 Min = ImGui::GetCursorScreenPos();
		const ImVec2 Max( Min.x + Size, Min.y + Size );
		ImDrawList* DrawList = ImGui::GetWindowDrawList();
		if ( IsUsable( Thumbnail ) )
		{
			const float32 Width = static_cast<float32>( Thumbnail->Texture->GetWidth() );
			const float32 Height = static_cast<float32>( Thumbnail->Texture->GetHeight() );
			const float32 Scale = Size / NMath::Max( Width, Height );
			const ImVec2 ImageMin( Min.x + ( Size - Width * Scale ) * 0.5f, Min.y + ( Size - Height * Scale ) * 0.5f );
			const ImVec2 ImageMax( ImageMin.x + Width * Scale, ImageMin.y + Height * Scale );
			NDebugUI::DrawChecker( DrawList, ImageMin, ImageMax, 6.0f );
			DrawList->AddImage( NDebugUI::GetImGuiTexture( Thumbnail->Texture->GetHandle() ), ImageMin, ImageMax );
		}
		else
		{
			DrawList->AddRectFilled( Min, Max, ImGui::GetColorU32( ImGuiCol_FrameBg ) );
		}
		DrawList->AddRect( Min, Max, ImGui::GetColorU32( ImGuiCol_Border ) );
		ImGui::Dummy( ImVec2( Size, Size ) );
	}

	bool IsTexturePath( const FString& Path )
	{
		for ( const FString& Extension : GetTextureExtensions() )
		{
			if ( Path.EndsWith( Extension, ESearchCase::IgnoreCase ) )
			{
				return true;
			}
		}
		return false;
	}

	bool DrawCandidates( FString& Path, const TArray<FString>& Files, const char* NoneText )
	{
		static char Filter[256] = {};
		if ( ImGui::IsWindowAppearing() )
		{
			Filter[0] = '\0';
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::InputTextWithHint( "##Filter", NEditorCulture::Text( "検索（パスも書けます）", "Search, or type a path" ), Filter, sizeof( Filter ) );
		const FString FilterText = Filter;
		bool bChanged = false;
		if ( FilterText.IsEmpty() && ImGui::Selectable( NoneText, Path.IsEmpty() ) )
		{
			Path.Empty();
			bChanged = true;
		}
		TArray<int32> Listed;
		bool bExactMatch = false;
		for ( int32 Index = 0; Index < Files.Num(); ++Index )
		{
			if ( FilterText.IsEmpty() || Files[Index].Contains( FilterText, ESearchCase::IgnoreCase ) )
			{
				Listed.Add( Index );
			}
			bExactMatch = bExactMatch || Files[Index] == FilterText;
		}
		if ( !bExactMatch && IsTexturePath( FilterText ) && ImGui::Selectable( *FString::Printf( NEditorCulture::Text( "「%s」を使う###UseTyped", "Use '%s'###UseTyped" ), *FilterText ) ) )
		{
			Path = FilterText;
			bChanged = true;
		}
		if ( Listed.IsEmpty() )
		{
			ImGui::TextDisabled( "%s", NEditorCulture::Text( "候補なし", "No images" ) );
			return bChanged;
		}
		const float32 RowHeight = RowThumbnailSize + ImGui::GetStyle().ItemSpacing.y;
		ImGui::BeginChild( "##Images", ImVec2( 0.0f, NMath::Min( 8.0f, static_cast<float32>( Listed.Num() ) ) * RowHeight ) );
		ImGuiListClipper Clipper;
		Clipper.Begin( Listed.Num(), RowHeight );
		while ( Clipper.Step() )
		{
			for ( int32 Row = Clipper.DisplayStart; Row < Clipper.DisplayEnd; ++Row )
			{
				const FString& File = Files[Listed[Row]];
				ImGui::PushID( Listed[Row] );
				DrawThumbnail( FindThumbnail( File ), RowThumbnailSize );
				ImGui::SameLine();
				ImGui::PushStyleVar( ImGuiStyleVar_SelectableTextAlign, ImVec2( 0.0f, 0.5f ) );
				if ( ImGui::Selectable( UI_TEXT( File ), File == Path, 0, ImVec2( 0.0f, RowThumbnailSize ) ) )
				{
					Path = File;
					bChanged = true;
				}
				ImGui::PopStyleVar();
				ImGui::PopID();
			}
		}
		ImGui::EndChild();
		if ( bChanged )
		{
			ImGui::CloseCurrentPopup(); // 候補は子ウィンドウの中にあるので、自分で閉じる。
		}
		return bChanged;
	}

	bool AcceptDroppedTexture( FString& Path )
	{
		bool bChanged = false;
		if ( ImGui::BeginDragDropTarget() )
		{
			const ImGuiPayload* Payload = ImGui::GetDragDropPayload(); // 画像でないものは、ドロップ先として強調しない。
			if ( Payload != nullptr && Payload->IsDataType( NDebugUI::WorldAssetPayloadType ) && Payload->Data != nullptr && Payload->DataSize > 1 )
			{
				const char* Data = static_cast<const char*>( Payload->Data );
				const FString Dropped( Data, Payload->DataSize - 1 );
				if ( Data[Payload->DataSize - 1] == '\0' && IsTexturePath( Dropped ) && ImGui::AcceptDragDropPayload( NDebugUI::WorldAssetPayloadType ) != nullptr )
				{
					Path = Dropped;
					bChanged = true;
				}
			}
			ImGui::EndDragDropTarget();
		}
		return bChanged;
	}
}

TArray<FString> NDebugUI::ListTextureFiles( const CAssetSubsystem& Assets )
{
	TArray<FString> Files = NFileSystem::ListFilesRecursive( Assets.GetRootDirectory(), GetTextureExtensions() );
	for ( const char* Folder : { "Textures", "Effects", "Icons" } )
	{
		for ( const FString& File : NFileSystem::ListFilesRecursive( Assets.GetEngineContentDirectory() / Folder, GetTextureExtensions() ) )
		{
			Files.Add( FString( "Engine:/" ) + Folder + "/" + File );
		}
	}
	return Files;
}

bool NDebugUI::TextureField( const char* Label, FString& Path, const TArray<FString>& Files, const char* NoneText )
{
	bool bChanged = false;
	const ImGuiStyle& Style = ImGui::GetStyle();
	const float32 FieldWidth = ImGui::CalcItemWidth(); // ほかの欄と、右のラベルの位置をそろえる。
	const float32 ThumbnailSize = ImGui::GetFrameHeight() + ImGui::GetTextLineHeight() + Style.ItemSpacing.y;
	const TSharedPtr<FThumbnail> Thumbnail = Path.IsEmpty() ? TSharedPtr<FThumbnail>() : FindThumbnail( Path );
	ImGui::PushID( Label );
	ImGui::BeginGroup();
	DrawThumbnail( Thumbnail, ThumbnailSize );
	if ( IsUsable( Thumbnail ) && ImGui::BeginItemTooltip() )
	{
		DrawThumbnail( Thumbnail, 256.0f );
		ImGui::EndTooltip();
	}
	ImGui::SameLine();
	ImGui::BeginGroup();
	ImGui::SetNextItemWidth( NMath::Max( 60.0f, FieldWidth - ThumbnailSize - Style.ItemSpacing.x ) );
	ImGui::SetNextWindowSizeConstraints( ImVec2( 360.0f, 0.0f ), ImVec2( FLT_MAX, FLT_MAX ) );
	if ( ImGui::BeginCombo( Label, Path.IsEmpty() ? NoneText : *Path, ImGuiComboFlags_HeightLargest ) )
	{
		bChanged = DrawCandidates( Path, Files, NoneText );
		ImGui::EndCombo();
	}
	else if ( !Path.IsEmpty() )
	{
		ImGui::SetItemTooltip( "%s", *Path );
	}
	if ( !Path.IsEmpty() && !bChanged )
	{
		if ( ImGui::SmallButton( NEditorCulture::Text( "外す", "Clear" ) ) )
		{
			Path.Empty();
			bChanged = true;
		}
		ImGui::SameLine();
		if ( IsUsable( Thumbnail ) )
		{
			ImGui::TextDisabled( "%d x %d", Thumbnail->Texture->GetWidth(), Thumbnail->Texture->GetHeight() );
		}
		else if ( Thumbnail )
		{
			ImGui::TextColored( ImVec4( 1.0f, 0.5f, 0.4f, 1.0f ), "%s", NEditorCulture::Text( "見つかりません", "Missing" ) );
		}
	}
	else
	{
		ImGui::Dummy( ImVec2( 0.0f, ImGui::GetTextLineHeight() ) ); // 選ぶ前と後で、下の欄が動かないようにする。
	}
	ImGui::EndGroup();
	ImGui::EndGroup();
	bChanged = AcceptDroppedTexture( Path ) || bChanged;
	ImGui::PopID();
	return bChanged;
}

void NDebugUI::TickTextureThumbnails()
{
	const double Now = ImGui::GetTime();
	for ( int32 Index = GThumbnails.Num() - 1; Index >= 0; --Index )
	{
		if ( Now - GThumbnails[Index]->LastUseTime > KeepSeconds )
		{
			GThumbnails.RemoveAt( Index );
		}
	}
}

void NDebugUI::ClearTextureThumbnails()
{
	GThumbnails.Empty();
}
