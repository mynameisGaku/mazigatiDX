#include "DeferredShaders.h"

#include "MazigatiEngineShaderSources.generated.h"

const char* NDeferredShaders::GetStaticModelInterfaceSource()
{
	return NEngineShaderSources::Deferred_StaticModelInterface;
}

const char* NDeferredShaders::GetGBufferWriteSource()
{
	return NEngineShaderSources::Deferred_GBufferWrite;
}

const char* NDeferredShaders::GetGBufferReadSource()
{
	return NEngineShaderSources::Deferred_GBufferRead;
}
