#include "Spatial/SpatialReachabilityRequest.h"
#include <cmath>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialReachabilityRequest::Validate(std::size_t ResultCapacity) const noexcept
{
	if (!Origin.Position.IsFinite() || Origin.Polygon == 0 || !std::isfinite(MaxCost) || MaxCost < 0.0
		|| MaxSearchNodes == 0 || MaxSearchNodes > FSpatialLimits::MaxSearchNodes)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Destinations.size() > FSpatialLimits::MaxDestinations || ResultCapacity < Destinations.size())
	{
		return ESpatialStatus::Capacity;
	}
	for (const FSpatialNavLocation& Goal : Destinations)
	{
		if (!Goal.Position.IsFinite() || Goal.Polygon == 0)
		{
			return ESpatialStatus::InvalidInput;
		}
	}
	return Destinations.empty() ? ESpatialStatus::Empty : ESpatialStatus::Ready;
}
}
