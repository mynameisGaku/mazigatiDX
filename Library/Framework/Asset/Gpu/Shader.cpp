// SPDX-License-Identifier: MIT
#include "Shader.h"

#include "Library/Core/File/File.h"
#include "Library/Core/Interfaces/Asset/AssetBackend.h"
#include "Library/Core/Memory/Memory.h"
#include "Library/Framework/Asset/Asset.h"

namespace
{
	// 失敗の理由を、呼び出し側に渡す（OutMessage が nullptr なら捨てる）
	void SetMessage( FString* OutMessage, const FString& Message )
	{
		if ( OutMessage != nullptr )
		{
			*OutMessage = Message;
		}
	}
}

TSharedPtr<CShader> CShader::Create( EShaderStage Stage, const void* Code, int32 NumBytes )
{
	IAssetBackend* Backend = NAssetService::GetBackend();
	if ( Backend == nullptr || !NAssetService::IsMainThread() || Code == nullptr || NumBytes < 1 )
	{
		return nullptr;
	}
	const int32 Shader = Backend->MakeShader( Stage, Code, NumBytes );
	if ( Shader < 0 )
	{
		return nullptr;
	}
	return TSharedPtr<CShader>( new CShader( Shader, Stage ) );
}

TSharedPtr<CShader> CShader::LoadFile( EShaderStage Stage, const FString& Path )
{
	TArray<uint8> Bytes;
	if ( !NFile::ReadAllBytes( Path, Bytes ) || Bytes.IsEmpty() )
	{
		return nullptr;
	}
	return Create( Stage, Bytes.GetData(), Bytes.Num() );
}

TSharedPtr<CShader> CShader::Compile( EShaderStage Stage, const FString& Source, const char* EntryPoint, FString* OutMessage, const char* ShaderModel )
{
	SetMessage( OutMessage, FString() );
	IAssetBackend* Backend = NAssetService::GetBackend();
	if ( Backend == nullptr || !NAssetService::IsMainThread() )
	{
		SetMessage( OutMessage, "the shader can be made only on the main thread" );
		return nullptr;
	}
	if ( Source.IsEmpty() || EntryPoint == nullptr || ShaderModel == nullptr )
	{
		SetMessage( OutMessage, "the source, the entry point and the shader model are required" );
		return nullptr;
	}
	TArray<uint8> Code;
	FString Message;
	if ( !Backend->CompileShader( Stage, Source.GetData(), Source.Len(), "shader.hlsl", EntryPoint, ShaderModel, Code, Message ) || Code.IsEmpty() )
	{
		SetMessage( OutMessage, Message );
		return nullptr;
	}
	TSharedPtr<CShader> Shader = Create( Stage, Code.GetData(), Code.Num() );
	if ( Shader == nullptr )
	{
		SetMessage( OutMessage, "the compiled shader cannot be used" );
	}
	return Shader;
}

TSharedPtr<CShader> CShader::CompileWithSceneLinearVariant( EShaderStage Stage, const FString& Source, const char* EntryPoint, FString* OutMessage, const char* ShaderModel )
{
	if ( Stage != EShaderStage::Pixel )
	{
		return Compile( Stage, Source, EntryPoint, OutMessage, ShaderModel ); // 版は、ピクセルシェーダーだけ
	}
	return CompileScenePixel( Source, EntryPoint, OutMessage, ShaderModel, false );
}

TSharedPtr<CShader> CShader::CompileSceneLinearPixel( const FString& Source, const char* EntryPoint, FString* OutMessage, const char* ShaderModel )
{
	return CompileScenePixel( Source, EntryPoint, OutMessage, ShaderModel, true );
}

TSharedPtr<CShader> CShader::LoadSceneLinearPixel( const FString& Path, const FString& Source )
{
	IAssetBackend* Backend = NAssetService::GetBackend(); // 登録と解放を受け持つ描画先。
	if ( !Backend || !NAssetService::IsMainThread() || Source.IsEmpty() )
	{
		return nullptr;
	}

	TArray<uint8> Data; // 生成ソースの直後にコンパイル済みのピクセルシェーダーが続く。
	if ( !NFile::ReadAllBytes( Path, Data ) || Data.Num() <= Source.Len() || FMemory::Memcmp( Data.GetData(), Source.GetData(), Source.Len() ) != 0 )
	{
		return nullptr;
	}
	const uint8* Code = Data.GetData() + Source.Len(); // 照合できたソースに続くバイトコード。
	const int32 CodeSize = Data.Num() - Source.Len(); // ソースを除いた長さ。
	constexpr EShaderStage Stage = EShaderStage::Pixel; // 線形の色を出す画素シェーダー。
	const int32 Shader = Backend->MakeShaderWithSceneLinearVariant( Stage, Code, CodeSize, Code, CodeSize ); // 同じ結果を両方の描画経路で使う。
	return Shader < 0 ? TSharedPtr<CShader>() : TSharedPtr<CShader>( new CShader( Shader, Stage ) );
}

TSharedPtr<CShader> CShader::CompileScenePixel( const FString& Source, const char* EntryPoint, FString* OutMessage, const char* ShaderModel, bool bSourceIsSceneLinear )
{
	constexpr EShaderStage Stage = EShaderStage::Pixel; // 線形の光を出力するのはピクセルシェーダー。
	SetMessage( OutMessage, FString() );
	IAssetBackend* Backend = NAssetService::GetBackend();
	if ( Backend == nullptr || !NAssetService::IsMainThread() )
	{
		SetMessage( OutMessage, "the shader can be made only on the main thread" );
		return nullptr;
	}
	if ( Source.IsEmpty() || EntryPoint == nullptr || ShaderModel == nullptr )
	{
		SetMessage( OutMessage, "the source, the entry point and the shader model are required" );
		return nullptr;
	}
	TArray<uint8> Code;
	FString Message;
	if ( !Backend->CompileShader( Stage, Source.GetData(), Source.Len(), "shader.hlsl", EntryPoint, ShaderModel, Code, Message ) || Code.IsEmpty() )
	{
		SetMessage( OutMessage, Message );
		return nullptr;
	}
	TArray<uint8> SceneCode; // 区間用のソースが別に必要な場合のバイト列。
	if ( !bSourceIsSceneLinear )
	{
		// 区間用の版では SCENE_LINEAR_OUTPUT を定義し、診断の行番号を元のソースに合わせる。
		const FString SceneSource = FString( "#define SCENE_LINEAR_OUTPUT 1\n#line 1\n" ) + Source;
		if ( !Backend->CompileShader( Stage, SceneSource.GetData(), SceneSource.Len(), "shader.hlsl", EntryPoint, ShaderModel, SceneCode, Message ) || SceneCode.IsEmpty() )
		{
			SetMessage( OutMessage, FString( "the scene-linear variant (SCENE_LINEAR_OUTPUT) could not be compiled: " ) + Message );
			return nullptr;
		}
	}
	const TArray<uint8>& LinearCode = bSourceIsSceneLinear ? Code : SceneCode; // 両方で使えるバイト列をそのまま渡す。
	const int32 Shader = Backend->MakeShaderWithSceneLinearVariant( Stage, Code.GetData(), Code.Num(), LinearCode.GetData(), LinearCode.Num() );
	if ( Shader < 0 )
	{
		SetMessage( OutMessage, "the compiled shader cannot be used" );
		return nullptr;
	}
	return TSharedPtr<CShader>( new CShader( Shader, Stage ) );
}

TSharedPtr<CShader> CShader::CompileFile( EShaderStage Stage, const FString& Path, const char* EntryPoint, FString* OutMessage, const char* ShaderModel )
{
	SetMessage( OutMessage, FString() );
	IAssetBackend* Backend = NAssetService::GetBackend();
	if ( Backend == nullptr || !NAssetService::IsMainThread() )
	{
		SetMessage( OutMessage, "the shader can be made only on the main thread" );
		return nullptr;
	}
	TArray<uint8> Bytes;
	if ( !NFile::ReadAllBytes( Path, Bytes ) || Bytes.IsEmpty() )
	{
		SetMessage( OutMessage, FString( "cannot read the file: " ) + Path );
		return nullptr;
	}
	if ( EntryPoint == nullptr || ShaderModel == nullptr )
	{
		SetMessage( OutMessage, "the entry point and the shader model are required" );
		return nullptr;
	}
	TArray<uint8> Code;
	FString Message;
	if ( !Backend->CompileShader( Stage, reinterpret_cast<const char*>( Bytes.GetData() ), Bytes.Num(), Path.GetData(), EntryPoint, ShaderModel, Code, Message ) || Code.IsEmpty() )
	{
		SetMessage( OutMessage, Message );
		return nullptr;
	}
	TSharedPtr<CShader> Shader = Create( Stage, Code.GetData(), Code.Num() );
	if ( Shader == nullptr )
	{
		SetMessage( OutMessage, "the compiled shader cannot be used" );
	}
	return Shader;
}

CShader::~CShader()
{
	NAssetService::ReleaseShader( Shader );
}

FShaderHandle CShader::GetShaderHandle() const
{
	return FShaderHandle( Shader, Stage );
}
