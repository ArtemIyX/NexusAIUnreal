#pragma once

#include "Spatial/SpatialExposureRaster.h"
#include "Spatial/SpatialPathProfile.h"
#include "Spatial/SpatialPathResult.h"
#include "Spatial/SpatialPathSegment.h"

namespace Nexus::Spatial
{
struct FSpatialPathContext
{
	FSpatialPathProfile Profile;
	FSpatialExposureLease Exposure;

	[[nodiscard]] NEXUSSPATIAL_API ESpatialStatus ValidateSource(const FSpatialRevision& Revision) const noexcept;
	[[nodiscard]] NEXUSSPATIAL_API bool Matches(const FSpatialPathContext& Other) const noexcept;
	// Validate the full context once with ValidateSource before measuring a route's segments.
	// Measure checks the two area factors used by this segment.
	[[nodiscard]] NEXUSSPATIAL_API FSpatialPathResult Measure(const FSpatialPathSegment& Segment) const noexcept;
};
}
