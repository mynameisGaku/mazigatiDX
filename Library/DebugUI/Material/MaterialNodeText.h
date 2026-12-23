// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/Material/MaterialGraph.h"

//=============================================================================
// ノードとピンの、エディタに出す説明。
//   ファイルや診断に使う名前は英語のまま変えず、日本語の名前は検索と説明にだけ使う。
//=============================================================================
struct FMaterialNodeText
{
	const char* JapaneseName = "";
	const char* Description = ""; // 表示中の言語の説明。
};

namespace NMaterialEditorUI
{
	FMaterialNodeText GetNodeText( EMaterialNodeKind Kind );
	// ピンの名前から、表示中の言語の説明を返す。名前だけで意味が分かるもの（A・B など）は nullptr
	const char* GetPinDescription( const char* PinName );
}
