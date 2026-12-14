#pragma once

#include "SpatialQueryPoseTest.h"
#include "Spatial/SpatialQueryLimits.h"
#include "Spatial/SpatialRay.h"
#include <array>
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialQueryRayBlock
{
	static constexpr std::size_t MaxPoses = 3;
	std::array<FSpatialRay, FSpatialQueryLimits::MaxRaysPerCandidate> Rays;
	FSpatialPoint ObservationEye;
	std::array<FSpatialQueryPoseTest, MaxPoses> Poses;
	std::size_t Candidate = 0;
	std::size_t Count = 0;
	std::size_t Clearance = 0;
	std::size_t PoseCount = 0;
	std::uint8_t CoincidentSampleMask = 0;
	bool bChecksShelter = true;
	bool bNeedsShelter = true;
};
}
