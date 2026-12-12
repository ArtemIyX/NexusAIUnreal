#pragma once

#include "SpatialQueryPoseTest.h"
#include "Spatial/SpatialQueryLimits.h"
#include "Spatial/SpatialRay.h"
#include <array>

namespace Nexus::Spatial
{
struct FSpatialQueryRayBlock
{
	static constexpr std::size_t MaxPoses = 3;
	std::array<FSpatialRay, FSpatialQueryLimits::MaxRaysPerCandidate> Rays;
	std::array<FSpatialQueryPoseTest, MaxPoses> Poses;
	std::size_t Candidate = 0;
	std::size_t Count = 0;
	std::size_t Clearance = 0;
	std::size_t PoseCount = 0;
	bool bChecksShelter = true;
	bool bNeedsShelter = true;
};
}
