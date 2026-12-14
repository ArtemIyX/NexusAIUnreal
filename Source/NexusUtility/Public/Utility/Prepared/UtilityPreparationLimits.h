#pragma once

#include "Utility/UtilityTypes.h"

namespace Nexus::Utility
{
struct FUtilityPreparationLimits
{
	static constexpr FUtilityIndex MaxBuckets = 256;
	static constexpr FUtilityIndex MaxCandidates = 16'384;
	static constexpr FUtilityIndex MaxSamplesPerCurve = 4'096;
	// Shared LUT references count toward validation work and the preflight byte budget.
	static constexpr FUtilityIndex MaxReferencedSamples = 4'194'304;
	static constexpr FUtilityIndex MaxPreparationBytes = 18 * 1024 * 1024;
};
}
