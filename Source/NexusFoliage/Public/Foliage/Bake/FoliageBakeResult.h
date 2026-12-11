#pragma once

#include "Foliage/Data/Structs/FoliageProfile.h"
#include <cstddef>

namespace Nexus::Foliage
{
struct FFoliageBakeResult
{
	FFoliageProfile Profile{};
	double MeanBias = 0.0;
	double MeanAbsoluteError = 0.0;
	double MaxAbsoluteError = 0.0;
	std::size_t WorstSample = 0;
	bool bUsedAuthoredDefault = false;
	bool bMeetsTolerance = false;
};
}
