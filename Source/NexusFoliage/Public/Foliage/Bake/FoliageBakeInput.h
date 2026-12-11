#pragma once

#include "Foliage/Data/Structs/FoliageProfile.h"
#include "Foliage/Bake/FoliageBakeSample.h"
#include <span>

namespace Nexus::Foliage
{
struct FFoliageBakeInput
{
	FFoliageProfile Authored{};
	std::span<const FFoliageBakeSample> FitSamples{};
	std::span<const FFoliageBakeSample> HoldoutSamples{};
	bool bHasHeightSplit = false;
	bool bHasAuthoredDefault = false;
	double HoldoutTolerance = 0.1;
};
}
