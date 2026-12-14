// SPDX-License-Identifier: MIT
#pragma once

struct FGXGeneratedAccess;

// ヘッダー解析で型と項目を収集する。コンパイル時には通常の C++ 宣言だけを残す。
#define GXCLASS( ... )
#define GXSTRUCT( ... )
#define GXENUM( ... )
#define GXUMETA( ... )
#define GXPROPERTY( ... )

// ファイルと行番号に対応する宣言を展開する。生成ヘッダーは最後にインクルードする。
#define GX_BODY_NAME_IMPL( File, Line ) File##_##Line##_BODY
#define GX_BODY_NAME( File, Line ) GX_BODY_NAME_IMPL( File, Line )
#define GXGENERATED_BODY() GX_BODY_NAME( GX_CURRENT_FILE_ID, __LINE__ )
