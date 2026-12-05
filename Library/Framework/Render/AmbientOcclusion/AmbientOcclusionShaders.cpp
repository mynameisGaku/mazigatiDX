#include "AmbientOcclusionShaders.h"

#include "MazigatiEngineShaderSources.generated.h"

const char* NAmbientOcclusionShaders::GetInputsSource()
{
	return NEngineShaderSources::AmbientOcclusion_OcclusionInputs;
}
