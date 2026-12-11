// SPDX-License-Identifier: MIT
#include "MaterialCompiler.h"

#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/Material/MaterialGraphCompiler.h"

const char* NMaterialSlabField::GetName( int32 Field )
{
	// SubstrateSlab のピンの並びと同じ
	static const char* const Names[NMaterialSlabField::Num] = { "BaseColor", "F0", "Roughness", "Metallic", "Emissive", "Opacity", "ClearCoat", "ClearCoatRoughness", "Subsurface", "Anisotropy", "ThinFilm", "Normal" };
	return Field >= 0 && Field < NMaterialSlabField::Num ? Names[Field] : "";
}

bool NMaterialVertexStage::CanEvaluate( const FMaterialInstruction& Instruction )
{
	switch ( Instruction.Op )
	{
	case EMaterialOp::Sample:
	case EMaterialOp::SampleTiled:
	case EMaterialOp::SceneDepth:
	case EMaterialOp::GlassTransmission:
	case EMaterialOp::Noise3DNormal:   // 画素の大きさ（ddx・ddy）で細部を弱める
		return false;
	case EMaterialOp::Input:
	{
		const EMaterialInput Input = static_cast<EMaterialInput>( Instruction.Sub );
		// 後ろの物までの長さは深度の画像を、面に沿った向きは画素の微分を使う
		return Input != EMaterialInput::OpaqueThickness && Input != EMaterialInput::WorldTangent && Input != EMaterialInput::WorldBitangent;
	}
	default:
		return true;
	}
}

void NMaterialVertexStage::MarkDependencies( const FMaterialProgram& Program, int32 Value, TArray<bool>& OutNeeded )
{
	OutNeeded.Empty();
	OutNeeded.SetNum( Program.Code.Num() );
	for ( int32 Index = 0; Index < OutNeeded.Num(); ++Index )
	{
		OutNeeded[Index] = false;
	}
	if ( Value < 0 || Value >= Program.Code.Num() )
	{
		return;
	}
	OutNeeded[Value] = true;
	// 命令は、使う値より後ろにある。後ろから前へたどれば、1 回で全部に届く
	for ( int32 Index = Value; Index >= 0; --Index )
	{
		if ( !OutNeeded[Index] )
		{
			continue;
		}
		const FMaterialInstruction& Instruction = Program.Code[Index];
		const int32 Operands[4] = { Instruction.A, Instruction.B, Instruction.C, Instruction.D };
		for ( int32 Operand : Operands )
		{
			if ( Operand >= 0 && Operand < Index )
			{
				OutNeeded[Operand] = true;
			}
		}
	}
}

FMaterialProgram NMaterialCompiler::Compile( const FMaterialDefinition& Definition, const FMaterialCapabilities& Capabilities )
{
	NMaterialGraphCompiler::FCompiler Compiler( Definition, Capabilities );
	return Compiler.Run();
}
