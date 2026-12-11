#pragma once

#include "Utility/UtilityFactSample.h"
#include "Utility/Profile/UtilityProfileLimits.h"

#include <array>

namespace Nexus::Utility
{
struct FUtilityAgentProviderFrame
{
	std::array<FUtilityFactSample, FUtilityProfileLimits::MaxFacts> BodyFacts;
	FUtilityIndex BodyCount = 0;
};
}
