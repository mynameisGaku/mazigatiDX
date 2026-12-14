// SPDX-License-Identifier: MIT
#include "ImGuiLayoutSettings.h"

#include "Library/Core/Interfaces/Platform/IPlatformFileSystem.h"
#include "Library/Platform/System/ProjectPaths.h"
#include "VendorModules/ImGui/imgui.h"

void CImGuiLayoutSettings::Initialize( bool bSaveIni )
{
	ImGuiIO& IO = ImGui::GetIO(); // 作成した文脈だけに適用する。
	IO.IniFilename = nullptr;
	if ( !bSaveIni )
	{
		return;
	}

	const FProjectPaths Paths; // ゲームまたはエディターを起動したプロジェクト。
	const IPlatformFileSystem& Files = NFileSystem::GetPlatformFileSystem(); // 配置を保存できない環境でも起動は続ける。
	const FString Saved = Paths.GetSavedDirectory(); // ほかのユーザー設定と同じ保存先。
	const FString Directory = Saved / "ImGui"; // プロジェクトごとのウィンドウ配置。
	Filename = Directory / "imgui.ini";
	if ( Files.EnsureDirectory( Saved ) && Files.IsDirectDirectory( Saved ) && Files.EnsureDirectory( Directory ) && Files.IsDirectDirectory( Directory ) )
	{
		IO.IniFilename = *Filename;
	}

	// 新しい設定は ImGui の初回フレームで読み込む。旧版の配置を使うときだけ、旧ファイルを読み取り専用で開く。
	if ( !Files.FileExists( Filename ) )
	{
		const FString Legacy = Files.FileExists( "imgui.ini" ) ? FString( "imgui.ini" ) : Paths.GetProjectRoot() / "imgui.ini"; // 旧版の作業フォルダーとプロジェクト直下を確認する。
		if ( Files.FileExists( Legacy ) )
		{
			ImGui::LoadIniSettingsFromDisk( *Legacy );
		}
	}
}
