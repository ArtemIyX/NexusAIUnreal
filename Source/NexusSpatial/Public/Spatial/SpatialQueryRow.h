#pragma once

#include "Spatial/SpatialExposureCoverage.h"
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
	double PathDistance = 0.0;
	double PathExposure = 0.0;
	ESpatialExposureCoverage PathExposureCoverage = ESpatialExposureCoverage::StaticFallback;
	double VisibleFraction = 0.0;
};
}
