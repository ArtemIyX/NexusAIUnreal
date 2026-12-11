#pragma once

#include "Utility/UtilityTargetSample.h"
#include "Utility/Profile/UtilityProfileLimits.h"

#include <array>

namespace Nexus::Utility
{
struct FUtilityAgentRecordedTarget
{
	FUtilityTargetKey Key;
	FUtilityTick ValidThrough = 0;
	std::array<FUtilityFactSample, FUtilityProfileLimits::MaxFacts> Facts;
	FUtilityIndex FactCount = 0;
};
}
