#pragma once

#include "Spatial/SpatialCoverTile.h"
#include "Spatial/SpatialStatus.h"

namespace Nexus::Spatial
{
struct FSpatialTileObservation
{
	FSpatialRevision Requested;
	FSpatialCoverLease Active;
	ESpatialStatus Status = ESpatialStatus::Unavailable;
};
}
