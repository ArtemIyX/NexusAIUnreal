#pragma once

#include "Spatial/SpatialNavLocation.h"
#include "Spatial/SpatialQueryKey.h"
#include "Spatial/SpatialQueryPose.h"

namespace Nexus::Spatial
{
struct FSpatialQueryRow
{
	FSpatialQueryKey Key;
	FSpatialNavLocation Location;
	FSpatialPoint Eye;
	ESpatialQueryPose Pose = ESpatialQueryPose::Crouch;
	double Score = 0.0;
	double PathCost = 0.0;
};
}
