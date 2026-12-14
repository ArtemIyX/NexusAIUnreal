#pragma once

#include "Spatial/SpatialCoverGenerator.h"
#include "Spatial/SpatialNavSnapshot.h"
#include "Spatial/SpatialTerrainTile.h"
#include "Spatial/SpatialTileObservation.h"

namespace Nexus::Spatial
{
struct FSpatialWorldTile
{
	FSpatialTileKey Key;
	FSpatialTileObservation Observation;
	FSpatialNavLease QueryNavigation;
	FSpatialTerrainLease Terrain;
#if WITH_EDITOR
	std::size_t PreviewHolders = 0;
	bool bIsManagedPreview = false;
#endif
	FSpatialCoverGenerator Job;
	std::uint64_t Generation = 0;
	bool bIsQueued = false;
	bool bIsRetired = false;

	void Release() noexcept;
};
}
