#pragma once

#include "Utility/Profile/UtilityProfileLimits.h"
#include <array>

namespace Nexus::Utility
{
struct FUtilityProfileConsideration
{
	std::uint32_t FactId = 0;
	FUtilityValue Minimum = 0.0F;
	FUtilityValue Maximum = 1.0F;
	std::array<FUtilityValue, FUtilityProfileLimits::CurveSamples> Samples{};
};
}
