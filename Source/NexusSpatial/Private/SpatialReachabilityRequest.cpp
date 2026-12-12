#include "Spatial/SpatialReachabilityRequest.h"
#include <cmath>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialReachabilityRequest::Validate(std::size_t ResultCapacity) const noexcept
{
	if (!FSpatialExposureRaster::Fits(Origin.Position) || Origin.Polygon == 0 || !std::isfinite(MaxCost) || MaxCost < 0.0
		|| !Path.Profile.IsValid()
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
		if (!FSpatialExposureRaster::Fits(Goal.Position) || Goal.Polygon == 0)
		{
			return ESpatialStatus::InvalidInput;
		}
	}
	return Destinations.empty() ? ESpatialStatus::Empty : ESpatialStatus::Ready;
}

ESpatialStatus FSpatialReachabilityRequest::Validate(std::size_t ResultCapacity, const FSpatialRevision& Revision) const noexcept
{
	const ESpatialStatus Valid = Validate(ResultCapacity);
	return Valid == ESpatialStatus::Ready ? Path.ValidateSource(Revision) : Valid;
}
}
