// SPDX-License-Identifier: MIT
#pragma once

// 書式文字列を受け取る引数を Microsoft の静的解析に知らせる。他の環境には注釈を持ち込まない。
#if defined( _MSC_VER )
	#include <sal.h>
	#define MAZIGATI_PRINTF_FORMAT _Printf_format_string_
#else
	#define MAZIGATI_PRINTF_FORMAT
#endif
