#pragma once

#include "Spatial/SpatialLimits.h"
#include "Spatial/SpatialQueryLimits.h"

namespace Nexus::Spatial
{
struct FSpatialQueryServiceLimits
{
	static constexpr std::size_t MaxSlots = 16;
	static constexpr std::size_t MaxTileRevisions = 16;
	static constexpr std::size_t MaxRaysPerTick = FSpatialLimits::MaxRays;
	static constexpr std::size_t MaxRaysPerMember = FSpatialQueryLimits::MaxRaysPerCandidate;
};
}
