// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"

class CAssetSubsystem;
class CShader;
enum class EShaderStage : int32;

namespace NSampleShaderSource
{
	// 仮想パスの HLSL を、指定した段と入口で作る。ファイルが無い場合やコンパイルに失敗した場合は空を返す。
	TSharedPtr<CShader> Compile( CAssetSubsystem& Assets, EShaderStage Stage, const char* VirtualPath, const char* EntryPoint );
}
