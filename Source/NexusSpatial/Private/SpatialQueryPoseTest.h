#pragma once

#include "Spatial/SpatialPoint.h"
#include "Spatial/SpatialQueryPose.h"
#include <cstddef>

namespace Nexus::Spatial
{
struct FSpatialQueryPoseTest
{
	FSpatialPoint Eye;
	ESpatialQueryPose Pose = ESpatialQueryPose::Crouch;
	std::size_t FirstRay = 0;
	std::size_t RayCount = 0;
	double Quality = 0.0;
};
}
