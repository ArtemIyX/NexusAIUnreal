#pragma once

#include "Spatial/SpatialLimits.h"
#include <cstddef>
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialOverwatchDefinition
{
	static constexpr std::size_t MaxCandidates = 64;
	static constexpr std::size_t MaxSamples = 8;
	static constexpr std::size_t MaxRays = MaxCandidates * MaxSamples;
	static constexpr double MaxEyeHeight = 10.0;
	static constexpr double MaxProjectionDistance = 2.0;

	std::uint64_t Id = 0;
	double Radius = 25.0;
	double MaxPathCost = 30.0;
	double MinVisibleFraction = 0.0;
	double EyeHeight = 1.6;
	double ProjectionDistance = 1.0;
	std::size_t ResultLimit = 3;
	std::size_t RayLimit = MaxRays;
	std::size_t SearchNodeLimit = FSpatialLimits::MaxSearchNodes;

	[[nodiscard]] NEXUSSPATIAL_API bool IsValid() const noexcept;
};
}
