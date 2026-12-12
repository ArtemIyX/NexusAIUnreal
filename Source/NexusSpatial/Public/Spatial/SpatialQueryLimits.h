#pragma once

#include "Spatial/SpatialCoverLimits.h"
#include <cstddef>

namespace Nexus::Spatial
{
struct FSpatialQueryLimits
{
	static constexpr std::size_t MaxCandidates = FSpatialCoverLimits::MaxSamples;
	static constexpr std::size_t MaxResults = 16;
	static constexpr std::size_t MaxPacketCandidates = 16;
	static constexpr std::size_t MaxRaysPerCandidate = 9;
	static constexpr std::size_t MaxRays = 1'024;
	static constexpr std::size_t MaxExcluded = MaxCandidates;
	static constexpr double MaxRadius = 100.0;
	static constexpr double MaxPathCost = 10'000.0;
	static constexpr double MaxCoordinate = 1.0e12;
};
}
