// SPDX-License-Identifier: MIT
#include "Source/Common/SampleShaderSource.h"

#include "Library/Core/Log/Log.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Gpu/Shader.h"

DEFINE_LOG_CATEGORY_STATIC( LogSampleShaders, Log )

TSharedPtr<CShader> NSampleShaderSource::Compile( CAssetSubsystem& Assets, EShaderStage Stage, const char* VirtualPath, const char* EntryPoint )
{
	// 実行フォルダーに依存せず、エンジン素材の置き場から探す。
	const TOptional<FString> Path = Assets.ResolvePath( VirtualPath );
	if ( !Path.IsSet() )
	{
		LOG( LogSampleShaders, Error, "Cannot find the shader %s", VirtualPath );
		return {};
	}
	// DxLib と DX12 の両方で、見本が従来使っていた Shader Model 4.0 を選ぶ。
	FString Error;
	TSharedPtr<CShader> Shader = CShader::CompileFile( Stage, Path.GetValue(), EntryPoint, &Error, "4_0" );
	if ( !Shader )
	{
		LOG( LogSampleShaders, Error, "Cannot compile the shader %s (%s): %s", VirtualPath, EntryPoint, *Error );
	}
	return Shader;
}
