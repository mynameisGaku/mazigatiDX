#pragma once
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/String.h"
#include "Library/DebugUI/Common/ImGuiTexture.h"
#include "VendorModules/ImGui/imgui.h"

//=============================================================================
// アセットのエディタ（スプライトシート・モデルのアニメーション）が共通で使う、ImGui の小さな部品
//   FString も ImGui も UTF-8 なので、そのまま渡せる。
//=============================================================================
#define UI_TEXT( Text ) ( *( Text ) )   // 表示用: ImGui::TextUnformatted( UI_TEXT( Name ) )。FString を ImGui に渡す場所の目印

namespace NDebugUI
{
	// コンテンツとワールドの素材一覧から渡す、終端を含む相対パス。
	constexpr const char* WorldAssetPayloadType = "WORLD_ASSET";

	// FString を編集する文字入力（変更されたら書き戻して true）
	bool InputString( const char* Label, FString& Value, ImGuiInputTextFlags Flags = 0 );
	bool InputStringWithHint( const char* Label, const char* Hint, FString& Value, ImGuiInputTextFlags Flags = 0 );

	// 名前を付けて保存するダイアログの保存ボタン。保存してよければ true を返す。
	// Path に別のファイルがあれば、1 回目は警告を出し、置き換えるボタンが押されるまで false を返す。Path を変えると警告は消える。
	// Extension は省略された拡張子を補って調べるため。CurrentPath（編集中のファイル）への保存は警告しない。
	bool SaveAsButton( const char* Label, const FString& Path, const char* Extension, const FString& CurrentPath );

	// 絞り込み付きの一覧で選んだときだけ Selected を更新する。複数の値が混在する間は選択印を付けない。
	bool FileCombo( const char* Label, FString& Selected, const TArray<FString>& Files, const char* NoneText = "(none)", bool bAllowNone = false, bool bMultipleValues = false );

	// 画像 Texture（TextureWidth x TextureHeight）の矩形 (X, Y, W, H) を Size の大きさで表示する（Nearest なら拡大してもドットのまま）
	void ImageRect( ImTextureID Texture, int32 TextureWidth, int32 TextureHeight, int32 X, int32 Y, int32 Width, int32 Height, const ImVec2& Size, bool bNearest = true );

	// 市松模様（透明な部分の背景）
	void DrawChecker( ImDrawList* DrawList, const ImVec2& Min, const ImVec2& Max, float CellSize = 8.0f );

	// 表示・非表示を切り替える目の印。bVisible でなければ斜線を入れる
	void DrawVisibilityIcon( ImDrawList& DrawList, const ImVec2& Center, bool bVisible, ImU32 Color );

	// ボタンの色を、未保存などの強調に変える
	void PushWarningColor();
	void PopWarningColor();

	// 秒を "0.250 s" のように
	FString FormatSeconds( float32 Seconds );
	FString FormatBytes( int64 Bytes );
}
