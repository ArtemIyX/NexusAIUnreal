#pragma once

#include "Utility/UtilityTypes.h"

namespace Nexus::Utility
{
struct FUtilityProfileLimits
{
	static constexpr FUtilityIndex MaxFacts = 64;
	static constexpr FUtilityIndex MaxBuckets = 16;
	static constexpr FUtilityIndex MaxOptions = 64;
	static constexpr FUtilityIndex MaxGateClauses = 8;
	static constexpr FUtilityIndex MaxConsiderations = 5;
	static constexpr FUtilityIndex CurveSamples = 64;
	static constexpr FUtilityIndex MaxCookedBytes = 256 * 1024;
};
}
