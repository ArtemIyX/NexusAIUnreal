#pragma once

#include "Spatial/SpatialLimits.h"
#include "Spatial/SpatialNavLocation.h"
#include "Spatial/SpatialPathContext.h"
#include "Spatial/SpatialStatus.h"
#include <span>

namespace Nexus::Spatial
{
struct FSpatialReachabilityRequest
{
	FSpatialNavLocation Origin;
	std::span<const FSpatialNavLocation> Destinations;
	double MaxCost = 0.0;
	std::size_t MaxSearchNodes = FSpatialLimits::MaxSearchNodes;
	FSpatialPathContext Path;

	[[nodiscard]] NEXUSSPATIAL_API ESpatialStatus Validate(std::size_t ResultCapacity, const FSpatialRevision& Revision) const noexcept;

	[[nodiscard]] NEXUSSPATIAL_API ESpatialStatus Validate(std::size_t ResultCapacity) const noexcept;
};
}
