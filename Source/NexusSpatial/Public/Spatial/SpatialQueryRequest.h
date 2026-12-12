#pragma once

#include "Spatial/SpatialCoverTile.h"
#include "Spatial/SpatialNavSnapshot.h"
#include "Spatial/SpatialOverwatchRequest.h"
#include "Spatial/SpatialPathContext.h"
#include "Spatial/SpatialQueryDefinition.h"
#include <optional>

namespace Nexus::Spatial
{
struct FSpatialQueryRequest
{
	FSpatialQueryDefinition Definition;
	FSpatialRevision Revision;
	FSpatialNavLocation Origin;
	FSpatialPoint Target;
	std::uint64_t TargetObstacle = 0;
	FSpatialCoverLease Cover;
	// Required to use fallback before a tactical tile is available. The caller acquires it before Begin.
	FSpatialNavLease Navigation;
	// Caller-supplied exclusions, including reservations or invalid positions. Copied by Begin.
	std::span<const FSpatialCoverKey> ExcludedCover;
	// Debug capture is optional and its bounded storage is allocated before query work begins.
	bool bCollectDiagnostics = false;
	FSpatialPathContext Path;
	// When present, replaces the v1 definition and target with a typed runtime query.
	std::optional<FSpatialOverwatchRequest> Overwatch;
};
}
