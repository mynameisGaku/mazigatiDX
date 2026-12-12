// SPDX-License-Identifier: MIT
#include "Library/Core/File/File.h"
#include "Library/Framework/Material/MaterialCompiler.h"
#include "Library/Framework/Material/MaterialHlsl.h"

#include "Library/Platform/DX12/Pipeline/Shader/DX12ShaderService.h"
#include <cstdio>

// リポジトリのルートで、ガラス見本の生成ソースとDXBCをエンジン資源に書く。失敗時は非ゼロを返す。
int main()
{
	const char* MaterialPath = "EngineContent/Materials/Surface/Glass.gxmaterial"; // エンジン標準のガラスの定義。
	const char* OutputPath = "EngineContent/Shaders/Material/GlassStudio.ps5.gxshader"; // 見本が準備する環境マップ付きの版。
	TArray<uint8> Json; // 材質グラフの定義。
	FMaterialDefinition Definition; // 資源から読んだガラスの定義。
	FString Error; // 材質グラフを読めなかったときの理由。
	if ( !NFile::ReadAllBytes( MaterialPath, Json ) || Json.IsEmpty() || !FMaterialDefinition::FromJson( FString( reinterpret_cast<const char*>( Json.GetData() ), Json.Num() ), Definition, &Error ) )
	{
		std::fprintf( stderr, "Could not load %s: %s\n", MaterialPath, *Error );
		return 1;
	}

	const FMaterialProgram Program = NMaterialCompiler::Compile( Definition, FMaterialCapabilities() ); // 見本と同じ機能で生成する材質の式。
	if ( !Program.bValid || !Program.bUsesGlassTransmission )
	{
		std::fprintf( stderr, "Expected a valid glass transmission material.\n" );
		return 1;
	}
	FMaterialHlslFeatures Features; // 見本が初回に準備する組み合わせ。
	Features.bEnvironmentMap = true;
	const FString Source = NMaterialHlsl::Generate( Program, Definition.CustomHlsl, Features ); // 実行時に照合される完全な生成ソース。

	CDX12ShaderService Compiler; // 実行時と同じコンパイルをデバイスなしで使う。
	TArray<uint8> Code; // DX12で使うピクセルシェーダーのバイトコード。
	if ( !Compiler.Compile( EShaderStage::Pixel, Source.GetData(), Source.Len(), "shader.hlsl", "main", "5_0", Code, Error ) )
	{
		std::fprintf( stderr, "%s\n", *Error );
		return 1;
	}

	TArray<uint8> Output; // 実行時の照合に使うソースに、DXBCを続ける。
	Output.Append( reinterpret_cast<const uint8*>( Source.GetData() ), Source.Len() );
	Output.Append( Code.GetData(), Code.Num() );
	if ( !NFile::WriteAllBytes( OutputPath, Output.GetData(), Output.Num() ) )
	{
		std::fprintf( stderr, "Could not write %s.\n", OutputPath );
		return 1;
	}
	std::printf( "Baked %s (%d bytes).\n", OutputPath, Output.Num() );
	return 0;
}
