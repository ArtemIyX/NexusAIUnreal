#pragma once

#include "Attention/Data/Enums/AttentionBand.h"
#include "Attention/Data/Structs/AttentionCue.h"

namespace Nexus::Attention::Tests
{
struct FAttentionHearingScenario
{
	double PhysicalDistanceMetres = 0.0;
	double SourceDb = 0.0;
	double NoiseFloorDb = 0.0;
	FAttentionDirection Direction;
	FAttentionDistance Distance;
	double Explanation = 1.0;
	double Focus = 0.0;
	double Load = 0.0;
	FAttentionCategoryId Category = 0;
	EAttentionBand Band = EAttentionBand::None;
	bool bIsHeard = false;
	bool bHasReflex = false;
	bool bHasCognitive = false;
	bool bIsPrimed = false;
};
}
