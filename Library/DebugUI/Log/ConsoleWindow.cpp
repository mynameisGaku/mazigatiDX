#include "Library/DebugUI/Common/EditorCulture.h"
#include "ConsoleWindow.h"

#include <cfloat>

#include "Library/Core/File/File.h"
#include "Library/Core/Types/CString.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/Framework/Console/BuiltinCommands.h"
#include "Library/Framework/Console/ConsoleParse.h"
#include "Library/Platform/System/FileSystem.h"
#include "Library/Platform/System/ProjectPaths.h"

namespace
{
	constexpr int32 MaxSuggestionRows = 8;

	FConsoleRegistry& GetRegistry( FConsoleWindowState& S ) { return S.Registry != nullptr ? *S.Registry : FConsoleRegistry::Global(); }
	FConsoleBuffer& GetOutput( FConsoleWindowState& S ) { return S.Output != nullptr ? *S.Output : NConsole::GetGlobalOutput(); }
	FConsoleHistory& GetHistory( FConsoleWindowState& S ) { return S.History != nullptr ? *S.History : NConsole::GetGlobalHistory(); }

	FString GetHistoryPath() { return FProjectPaths().GetConsoleHistoryFile(); }

	ImVec4 LineColor( EConsoleLine Kind )
	{
		switch ( Kind )
		{
		case EConsoleLine::Command: return ImVec4( 0.55f, 0.85f, 1.0f, 1.0f );
		case EConsoleLine::Warning: return ImVec4( 1.0f, 0.85f, 0.4f, 1.0f );
		case EConsoleLine::Error: return ImVec4( 1.0f, 0.45f, 0.4f, 1.0f );
		default: return ImGui::GetStyleColorVec4( ImGuiCol_Text );
		}
	}

	bool HasVisibleSuggestions( const FConsoleWindowState& S )
	{
		return !S.Suggestions.IsEmpty() && !S.bDismissed;
	}

	// 入力欄の中身を、外から入れ替える（次のフレームに反映される。入力欄にはフォーカスを戻す）
	void SetInputText( FConsoleWindowState& S, const FString& Line, bool bCompact )
	{
		NCString::Format( S.Input, sizeof( S.Input ), "%s", *Line );
		S.ProgrammaticText = Line;
		S.bFocusCommandLine = bCompact;
		S.bFocusInput = !bCompact;
		S.Selected = INDEX_NONE;
		S.bListAll = false;
		S.bDismissed = false;
		S.LastInput.Empty();
		S.Suggestions.Empty();
		GetHistory( S ).ResetNavigation();
		++S.InputGeneration;
	}

	FString ApplySuggestion( const FString& Line, const FConsoleSuggestion& Suggestion )
	{
		FString NewLine = Line.Left( Suggestion.ReplaceFrom ) + Suggestion.Text;
		if ( Suggestion.bAppendSpace )
		{
			NewLine += " ";
		}
		return NewLine;
	}

	// 入力が変わったら、候補（予測変換）と、使い方の表示を作り直す
	void UpdateSuggestions( FConsoleWindowState& S )
	{
		const FString Line = S.Input;
		if ( S.Selected != INDEX_NONE && !GetHistory( S ).IsNavigating() && Line == S.ProgrammaticText && !S.bDismissed )
		{
			return;
		}
		const FString Key = ( GetHistory( S ).IsNavigating() ? "\x02" : S.bListAll ? "\x01" : "\x03" ) + Line; // 同じ文字列でも履歴と補完では候補が異なる。
		if ( Key == S.LastInput )
		{
			return;
		}
		S.LastInput = Key;
		S.SuggestionInput = Line;

		S.Suggestions.Empty();
		S.CommandName.Empty();
		S.ActiveArg = INDEX_NONE;
		S.Selected = INDEX_NONE;
		if ( GetHistory( S ).IsNavigating() )
		{
			// 最新の行を下に並べる。履歴を移動しても元の下書きは履歴側で保持する。
			for ( const FString& Entry : GetHistory( S ).GetAll() )
			{
				FConsoleSuggestion Item; // 履歴は引数を含めて一行全体を戻す。
				Item.Text = Entry;
				Item.bAppendSpace = false;
				Item.bFromHistory = true;
				if ( Entry == Line )
				{
					S.Selected = S.Suggestions.Num();
				}
				S.Suggestions.Add( Item );
			}
			return;
		}
		if ( Line.TrimStartAndEnd().IsEmpty() && !S.bListAll )
		{
			return;
		}

		const FConsoleCompletion Completion = GetRegistry( S ).Complete( Line );
		if ( Completion.Command != nullptr )
		{
			S.CommandName = Completion.Command->Name;
		}
		S.ActiveArg = Completion.ActiveArg;

		for ( int32 i = 0; i < Completion.Candidates.Num(); ++i )
		{
			FConsoleSuggestion Suggestion;
			Suggestion.Text = Completion.Candidates[i];
			Suggestion.Description = Completion.Descriptions.IsValidIndex( i ) ? Completion.Descriptions[i] : FString();
			Suggestion.ReplaceFrom = Completion.ReplaceFrom;
			S.Suggestions.Add( Suggestion );
		}
		// すでに打ち終えている（候補が自分自身だけ）なら、候補は出さない。使い方の表示で足りる
		if ( S.Suggestions.Num() == 1 && Line.Mid( Completion.ReplaceFrom ).Equals( S.Suggestions[0].Text, ESearchCase::IgnoreCase ) )
		{
			S.Suggestions.Empty();
		}

		// 同じ書き出しの履歴
		for ( const FString& Match : GetHistory( S ).FindMatches( Line, 4 ) )
		{
			FConsoleSuggestion Suggestion;
			Suggestion.Text = Match;
			Suggestion.Description = NEditorCulture::Text( "履歴", "history" );
			Suggestion.ReplaceFrom = 0;
			Suggestion.bAppendSpace = false;
			Suggestion.bFromHistory = true;
			S.Suggestions.Add( Suggestion );
		}
	}

	//-------------------------------------------------------------------------
	// 入力欄のコールバック（履歴・補完）
	//-------------------------------------------------------------------------
	void SetCallbackText( ImGuiInputTextCallbackData* Data, FConsoleWindowState& S, const FString& Line )
	{
		Data->DeleteChars( 0, Data->BufTextLen );
		Data->InsertChars( 0, *Line );
		Data->CursorPos = Data->BufTextLen;
		Data->SelectionStart = Data->SelectionEnd = Data->CursorPos;
		S.ProgrammaticText = Data->Buf;
	}

	// 候補一覧を維持しながら、選択した内容をその場で入力欄に反映する。
	void StepSuggestion( ImGuiInputTextCallbackData* Data, FConsoleWindowState& S, bool bReverse )
	{
		const int32 Count = S.Suggestions.Num(); // 呼び出し元で一つ以上あることを確認済み。
		S.Selected = S.Selected == INDEX_NONE ? ( bReverse ? Count - 1 : 0 ) : ( S.Selected + ( bReverse ? Count - 1 : 1 ) ) % Count;
		SetCallbackText( Data, S, ApplySuggestion( S.SuggestionInput, S.Suggestions[S.Selected] ) );
	}

	// ImGui が受け取った編集、上下キー、Tab を両方の入力欄で処理する。
	int InputCallback( ImGuiInputTextCallbackData* Data )
	{
		FConsoleWindowState& S = *static_cast<FConsoleWindowState*>( Data->UserData );
		FConsoleHistory& History = GetHistory( S );

		if ( Data->EventFlag == ImGuiInputTextFlags_CallbackEdit )
		{
			// 打ち込んで変わったとき（こちらで入れ替えた直後は除く）
			if ( S.ProgrammaticText != Data->Buf || History.IsNavigating() || S.Selected != INDEX_NONE )
			{
				History.ResetNavigation();
				S.Selected = INDEX_NONE;
				S.bDismissed = false;
				S.bListAll = false;
			}
		}
		else if ( Data->EventFlag == ImGuiInputTextFlags_CallbackHistory )
		{
			const bool bUp = Data->EventKey == ImGuiKey_UpArrow;
			if ( HasVisibleSuggestions( S ) && !History.IsNavigating() && !ImGui::GetIO().KeyCtrl && ( Data->BufTextLen != 0 || S.bListAll ) )
			{
				StepSuggestion( Data, S, bUp );
			}
			else
			{
				const FString Current = Data->Buf;
				S.bDismissed = false;
				S.bListAll = false;
				const FString NewLine = bUp ? History.Previous( Current ) : History.Next( Current );
				SetCallbackText( Data, S, NewLine );
				S.Selected = INDEX_NONE;
			}
		}
		else if ( Data->EventFlag == ImGuiInputTextFlags_CallbackCompletion )
		{
			if ( HasVisibleSuggestions( S ) )
			{
				History.ResetNavigation();
				StepSuggestion( Data, S, ImGui::GetIO().KeyShift );
			}
			else
			{
				S.bDismissed = false;
				S.bListAll = true;
				S.LastInput.Empty();
			}
		}
		return 0;
	}

	//-------------------------------------------------------------------------
	// 画面の部品
	//-------------------------------------------------------------------------
	int32 CountInfoLines( const FConsoleCommandInfo* Info )
	{
		if ( Info == nullptr )
		{
			return 0;
		}
		int32 Lines = 1 + ( Info->Description.IsEmpty() ? 0 : 1 );
		for ( const FConsoleArgDesc& Arg : Info->Args )
		{
			if ( !Arg.Description.IsEmpty() )
			{
				++Lines;
			}
		}
		return Lines;
	}

	// コマンドの使い方（いま入力している引数を強調）、コマンドの説明、説明のある引数の説明
	void DrawInfoPanel( const FConsoleCommandInfo& Info, int32 ActiveArg )
	{
		const ImVec4 Accent( 0.55f, 0.85f, 1.0f, 1.0f );
		const ImVec4 Highlight( 1.0f, 0.85f, 0.4f, 1.0f );
		const ImVec4 Normal = ImGui::GetStyleColorVec4( ImGuiCol_Text );
		const ImVec4 Dim = ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled );

		ImGui::TextColored( Accent, "%s", UI_TEXT( Info.Name ) );
		for ( int32 i = 0; i < Info.Args.Num(); ++i )
		{
			const FConsoleArgDesc& Arg = Info.Args[i];
			const FString Body = Arg.Name + ":" + Arg.TypeName;
			const FString Text = Arg.bOptional ? "[" + Body + "]" : "<" + Body + ">";
			ImGui::SameLine( 0.0f, 6.0f );
			ImGui::TextColored( i == ActiveArg ? Highlight : Normal, "%s", UI_TEXT( Text ) );
		}
		if ( !Info.Description.IsEmpty() )
		{
			ImGui::TextColored( Dim, "%s", UI_TEXT( Info.Description ) );
		}
		for ( int32 i = 0; i < Info.Args.Num(); ++i )
		{
			const FConsoleArgDesc& Arg = Info.Args[i];
			if ( Arg.Description.IsEmpty() )
			{
				continue;   // 説明が無い引数は、詳しくは出さない
			}
			const FString Head = Arg.Name + ( Arg.bOptional ? " (optional)" : "" ) + ": ";
			ImGui::TextColored( i == ActiveArg ? Highlight : Dim, "  %s%s", UI_TEXT( Head ), UI_TEXT( Arg.Description ) );
		}
	}
	// 履歴と補完の候補を選択行が見える範囲だけ並べる。短い欄では説明を省く。
	void DrawSuggestionRows( FConsoleWindowState& S, bool bCompact )
	{
		const int32 NumSuggestions = S.Suggestions.Num(); // 一覧に出す前の総数。
		float NameWidth = 0.0f;
		for ( const FConsoleSuggestion& Suggestion : S.Suggestions )
		{
			NameWidth = NMath::Max( NameWidth, ImGui::CalcTextSize( UI_TEXT( Suggestion.Text ) ).x );
		}
		const float DescriptionColumn = NMath::Min( NameWidth + 28.0f, 360.0f );

		// 選んでいる候補が見える範囲を表示する
		int32 First = 0;
		if ( NumSuggestions > MaxSuggestionRows && S.Selected != INDEX_NONE )
		{
			First = NMath::Clamp( S.Selected - MaxSuggestionRows + 1, 0, NumSuggestions - MaxSuggestionRows );
		}
		const int32 Last = NMath::Min( First + MaxSuggestionRows, NumSuggestions );
		int32 Clicked = INDEX_NONE;
		for ( int32 i = First; i < Last; ++i )
		{
			const FConsoleSuggestion& Suggestion = S.Suggestions[i];
			ImGui::PushID( i );
			if ( ImGui::Selectable( UI_TEXT( Suggestion.Text ), S.Selected == i, ImGuiSelectableFlags_NoAutoClosePopups, ImVec2( bCompact ? 0.0f : DescriptionColumn - 8.0f, 0.0f ) ) )
			{
				Clicked = i;
			}
			if ( !bCompact && !Suggestion.Description.IsEmpty() )
			{
				ImGui::SameLine( DescriptionColumn );
				ImGui::TextDisabled( "%s", UI_TEXT( Suggestion.Description ) );
			}
			ImGui::PopID();
		}
		if ( NumSuggestions > MaxSuggestionRows )
		{
			ImGui::TextDisabled( "  %d - %d / %d", First + 1, Last, NumSuggestions );
		}
		if ( Clicked != INDEX_NONE )
		{
			SetInputText( S, ApplySuggestion( S.SuggestionInput, S.Suggestions[Clicked] ), bCompact );
			S.bDismissed = true;
		}
	}

	// 二つの入力欄に同じキー操作を適用する。使用中の欄だけが Esc やフォーカスを受け取る。
	bool DrawCommandInput( FConsoleWindowState& S, bool bCompact )
	{
		bool& bFocus = bCompact ? S.bFocusCommandLine : S.bFocusInput; // 次に入力を受け取る欄。
		bool& bWasActive = bCompact ? S.bCommandLineWasActive : S.bInputWasActive; // Esc でフォーカスが外れる前の状態。
		if ( bFocus )
		{
			ImGui::SetKeyboardFocusHere();
			bFocus = false;
		}
		const ImGuiInputTextFlags Flags = ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory | ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackEdit; // 入力と確定を同じ経路に通す。
		const FString Before = S.Input; // Esc で候補だけを閉じるために入力を退避する。
		ImGui::PushID( S.InputGeneration );
		const bool bEnter = ImGui::InputTextWithHint( "##ConsoleInput", NEditorCulture::Text( "コマンドを入力", "Enter command" ), S.Input, sizeof( S.Input ), Flags, InputCallback, &S ); // 選択した候補も Enter で実行する。
		const bool bActive = ImGui::IsItemActive(); // フォーカスが他へ移ったら候補を閉じる。
		ImGui::PopID();
		if ( bWasActive && ImGui::IsKeyPressed( ImGuiKey_Escape, false ) )
		{
			const bool bDismiss = HasVisibleSuggestions( S ); // 初回は候補、次は入力を消す。
			SetInputText( S, bDismiss ? Before : FString(), bCompact );
			S.bDismissed = bDismiss;
		}
		bWasActive = bActive;
		if ( bEnter )
		{
			const FString Line = S.Input; // 実行時に入力欄や言語が変わるため複製する。
			SetInputText( S, FString(), bCompact );
			if ( !Line.TrimStartAndEnd().IsEmpty() )
			{
				NDebugUI::ExecuteInConsole( S, Line );
			}
		}
		return bActive && !bEnter;
	}

}

//=============================================================================
// 公開
//=============================================================================
void NDebugUI::LoadConsoleHistory( FConsoleWindowState& State )
{
	State.bHistoryLoaded = true;
	TArray<uint8> Raw;
	if ( !NFile::ReadAllBytes( GetHistoryPath(), Raw ) )
	{
		return;
	}
	// UTF-8 の BOM は読み飛ばす
	const int32 Num = Raw.Num();
	int32 Start = Num >= 3 && Raw[0] == 0xEF && Raw[1] == 0xBB && Raw[2] == 0xBF ? 3 : 0;

	// 1 行ずつ（LF 区切り。行末の CR は捨て、空の行は読み飛ばす）
	TArray<FString> Lines;
	while ( Start <= Num )
	{
		int32 End = Start;
		while ( End < Num && Raw[End] != '\n' )
		{
			++End;
		}
		int32 LineEnd = End;
		if ( LineEnd > Start && Raw[LineEnd - 1] == '\r' )
		{
			--LineEnd;
		}
		if ( LineEnd > Start )
		{
			const FString Line( reinterpret_cast<const char*>( Raw.GetData() ) + Start, LineEnd - Start );
			Lines.Add( Line );
		}
		Start = End + 1;
	}
	GetHistory( State ).SetAll( Lines );
}

void NDebugUI::SaveConsoleHistory( FConsoleWindowState& State )
{
	const FString Path = GetHistoryPath();
	NFileSystem::EnsureDirectory( FProjectPaths().GetSavedDirectory() );
	FFile File;
	if ( !File.Open( Path, FFile::EMode::Write ) )
	{
		return;
	}
	for ( const FString& Line : GetHistory( State ).GetAll() )
	{
		File.Write( *Line, static_cast<usize>( Line.Len() ) );
		File.Write( "\n", 1 );
	}
}

EConsoleResult NDebugUI::ExecuteInConsole( FConsoleWindowState& State, const FString& Line )
{
	FConsoleBuffer& Output = GetOutput( State );
	Output.Write( EConsoleLine::Command, "> " + Line );
	GetHistory( State ).Add( Line );
	const EConsoleResult Result = GetRegistry( State ).Execute( Line, Output );
	SaveConsoleHistory( State );
	State.bScrollToBottom = true;
	return Result;
}

void NDebugUI::DrawConsoleCommandLine( FConsoleWindowState& S )
{
	if ( !S.bHistoryLoaded )
	{
		LoadConsoleHistory( S );
	}
	const bool bWasActive = S.bCommandLineWasActive; // 他のパネルへのクリックでは候補を開かない。
	const bool bActive = DrawCommandInput( S, true ); // クリック中は候補のボタンを離すフレームまで残す。
	if ( !bActive && !bWasActive && !S.bChoosingCommand )
	{
		return;
	}
	UpdateSuggestions( S );
	S.bChoosingCommand = false;
	if ( !HasVisibleSuggestions( S ) )
	{
		return;
	}
	const ImVec2 Origin = ImGui::GetItemRectMin(); // ステータスバー上端。
	const float Width = ImGui::GetItemRectSize().x; // 入力欄と候補欄の幅を揃える。
	const int32 Count = S.Suggestions.Num(); // 表示し切れないときは行数の表示を足す。
	const int32 Rows = NMath::Min( Count, MaxSuggestionRows ) + ( Count > MaxSuggestionRows ? 1 : 0 ); // 表示する行の数。
	const float Height = Rows * ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().WindowPadding.y * 2.0f; // 候補の全高。
	const ImVec2 Top( Origin.x, Origin.y - Height - 2.0f ); // 入力欄を覆わないよう上に開く。
	if ( !bActive && !ImGui::IsMouseHoveringRect( Top, ImVec2( Origin.x + Width, Origin.y ), false ) )
	{
		return;
	}
	S.bChoosingCommand = ImGui::IsMouseDown( ImGuiMouseButton_Left ) && ImGui::IsMouseHoveringRect( Top, ImVec2( Origin.x + Width, Origin.y ), false );
	ImGui::SetNextWindowViewport( ImGui::GetWindowViewport()->ID );
	ImGui::SetNextWindowPos( Top );
	ImGui::SetNextWindowSize( ImVec2( Width, Height ) );
	if ( ImGui::Begin( "##CommandSuggestions", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNavFocus ) )
	{
		DrawSuggestionRows( S, true );
	}
	ImGui::End();
}

void NDebugUI::DrawConsoleWindow( FConsoleWindowState& S, bool* pOpen )
{
	if ( !S.bHistoryLoaded )
	{
		LoadConsoleHistory( S );
	}

	const ImGuiViewport* MainViewport = ImGui::GetMainViewport();
	const float Width = NMath::Min( 860.0f, MainViewport->Size.x - 40.0f );
	const float Height = NMath::Min( 460.0f, MainViewport->Size.y - 60.0f );
	ImGui::SetNextWindowPos( ImVec2( MainViewport->Pos.x + 20.0f, MainViewport->Pos.y + MainViewport->Size.y - Height - 20.0f ), ImGuiCond_FirstUseEver );
	ImGui::SetNextWindowSize( ImVec2( Width, Height ), ImGuiCond_FirstUseEver );
	if ( !ImGui::Begin( NEditorCulture::Text( "コンソール###Console", "Console###Console" ), pOpen ) )
	{
		ImGui::End();
		return;
	}

	FConsoleRegistry& Registry = GetRegistry( S );
	FConsoleBuffer& Output = GetOutput( S );

	// ツールバー
	if ( ImGui::Button( NEditorCulture::Text( "消去", "Clear" ) ) )
	{
		Output.Clear();
		S.bScrollToBottom = true;
	}
	ImGui::SameLine();
	if ( ImGui::Button( NEditorCulture::Text( "コピー", "Copy" ) ) )
	{
		ImGui::SetClipboardText( *Output.ToText() );
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth( 200.0f );
	ImGui::InputTextWithHint( "##Filter", NEditorCulture::Text( "検索", "filter output" ), S.Filter, sizeof( S.Filter ) );

	UpdateSuggestions( S );

	// 下の部分（使い方・候補・入力欄）の高さ
	const ImGuiStyle& Style = ImGui::GetStyle();
	const float LineHeight = ImGui::GetTextLineHeightWithSpacing();
	const FConsoleCommandInfo* Info = S.CommandName.IsEmpty() ? nullptr : Registry.Find( S.CommandName );
	const int32 InfoLines = CountInfoLines( Info );
	const bool bShowSuggestions = HasVisibleSuggestions( S );
	const int32 NumSuggestions = S.Suggestions.Num();
	const int32 SuggestionRows = bShowSuggestions ? NMath::Min( NumSuggestions, MaxSuggestionRows ) + ( NumSuggestions > MaxSuggestionRows ? 1 : 0 ) : 0;
	float Footer = ImGui::GetFrameHeightWithSpacing() + Style.ItemSpacing.y;
	if ( InfoLines > 0 )
	{
		Footer += InfoLines * LineHeight + Style.ItemSpacing.y * 2.0f + 2.0f;
	}
	if ( SuggestionRows > 0 )
	{
		Footer += SuggestionRows * LineHeight + Style.ItemSpacing.y * 2.0f + 2.0f;
	}

	//-------------------------------------------------------------------------
	// 出力
	//-------------------------------------------------------------------------
	ImGui::BeginChild( "##ConsoleOutput", ImVec2( 0.0f, -Footer ), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar );
	const bool bAtBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2.0f;
	{
		TArray<int32> Visible;
		const bool bFilter = S.Filter[0] != '\0';
		const FString FilterText = bFilter ? FString( S.Filter ) : FString();
		if ( bFilter )
		{
			for ( int32 i = 0; i < Output.Num(); ++i )
			{
				if ( Output.Get( i ).Text.Contains( FilterText, ESearchCase::IgnoreCase ) )
				{
					Visible.Add( i );
				}
			}
		}
		const int32 Count = bFilter ? Visible.Num() : Output.Num();

		ImGuiListClipper Clipper;
		Clipper.Begin( Count );
		while ( Clipper.Step() )
		{
			for ( int32 Row = Clipper.DisplayStart; Row < Clipper.DisplayEnd; ++Row )
			{
				const FConsoleLine& Line = Output.Get( bFilter ? Visible[Row] : Row );
				ImGui::PushStyleColor( ImGuiCol_Text, LineColor( Line.Kind ) );
				ImGui::TextUnformatted( UI_TEXT( Line.Text ) );
				ImGui::PopStyleColor();
			}
		}
		Clipper.End();

		if ( ImGui::BeginPopupContextWindow( "##ConsoleOutputMenu" ) )
		{
			if ( ImGui::MenuItem( "Copy all" ) )
			{
				ImGui::SetClipboardText( *Output.ToText() );
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "消去", "Clear" ) ) )
			{
				Output.Clear();
				S.bScrollToBottom = true;
			}
			ImGui::EndPopup();
		}
	}
	// 新しい出力は、一番下を見ているときだけ追いかける（上を読んでいるときは動かさない）
	if ( Output.GetRevision() != S.LastOutputRevision )
	{
		if ( bAtBottom || S.bScrollToBottom )
		{
			ImGui::SetScrollHereY( 1.0f );
		}
		S.LastOutputRevision = Output.GetRevision();
		S.bScrollToBottom = false;
	}
	ImGui::EndChild();

	//-------------------------------------------------------------------------
	// コマンドの使い方・引数の説明
	//-------------------------------------------------------------------------
	if ( Info != nullptr )
	{
		ImGui::Separator();
		DrawInfoPanel( *Info, S.ActiveArg );
	}

	//-------------------------------------------------------------------------
	// 予測変換（候補）
	//-------------------------------------------------------------------------
	if ( bShowSuggestions )
	{
		ImGui::Separator();
		DrawSuggestionRows( S, false );
	}

	//-------------------------------------------------------------------------
	// 入力欄
	//-------------------------------------------------------------------------
	ImGui::AlignTextToFramePadding();
	ImGui::TextColored( ImVec4( 0.55f, 0.85f, 1.0f, 1.0f ), ">" );
	ImGui::SameLine();
	ImGui::SetNextItemWidth( -FLT_MIN );
	DrawCommandInput( S, false );
	ImGui::End();
}
