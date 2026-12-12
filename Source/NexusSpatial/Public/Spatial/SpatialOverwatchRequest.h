#pragma once

#include "Spatial/SpatialObservationSample.h"
#include "Spatial/SpatialOverwatchDefinition.h"
#include "Spatial/SpatialTerrainTile.h"
#include <span>

namespace Nexus::Spatial
{
struct FSpatialOverwatchRequest
{
	FSpatialOverwatchDefinition Definition;
	std::span<const FSpatialObservationSample> Samples;
	FSpatialTerrainLease Terrain;

	// Zero indicates invalid samples or an unrepresentable total.
	[[nodiscard]] NEXUSSPATIAL_API double GetWeightSum() const noexcept;
};
}
