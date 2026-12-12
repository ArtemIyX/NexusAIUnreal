#pragma once

#include "Spatial/SpatialOverwatchRequest.h"
#include "Spatial/SpatialPathContext.h"
#include "Spatial/SpatialQueryDefinition.h"
#include "Spatial/SpatialRevision.h"
#include "Spatial/SpatialTileHandle.h"
#include "Spatial/SpatialCoverKey.h"
#include "Spatial/SpatialPoint.h"
#include <optional>
#include <span>

namespace Nexus::Spatial
{
struct FSpatialWorldQueryRequest
{
	FSpatialTileHandle Tile;
	FSpatialRevision Revision;
	FSpatialQueryDefinition Definition;
	// These metre coordinates and exclusions come from the caller's sanctioned observations.
	FSpatialPoint Origin;
	FSpatialPoint Target;
	std::span<const FSpatialCoverKey> ExcludedCover;
	double OriginProjectionDistance = 1.0;
	std::uint64_t TargetObstacle = 0;
	std::uint64_t Requester = 0;
	std::uint64_t Sequence = 0;
	std::uint8_t Priority = 0;
	bool bCollectDiagnostics = false;
	FSpatialPathContext Path;
	// The world pins the currently published terrain when the caller leaves its lease empty.
	std::optional<FSpatialOverwatchRequest> Overwatch;
};
}
