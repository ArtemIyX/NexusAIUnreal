#pragma once

#include "Spatial/SpatialLimits.h"
#include "Spatial/SpatialQueryKind.h"
#include "Spatial/SpatialQueryLimits.h"
#include "Spatial/SpatialQueryWeights.h"
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialQueryDefinition
{
	std::uint64_t Id = 0;
	ESpatialQueryKind Kind = ESpatialQueryKind::FindCover;
	FSpatialQueryWeights Weights;
	double Radius = 25.0;
	double MaxPathCost = 30.0;
	double MinCoverage = 0.6;
	std::size_t CandidateLimit = FSpatialQueryLimits::MaxCandidates;
	std::size_t ResultLimit = 3;
	std::size_t TopK = 8;
	std::size_t RayLimit = 128;
	std::size_t SearchNodeLimit = FSpatialLimits::MaxSearchNodes;
	bool bAllowsNavFallback = false;

	[[nodiscard]] NEXUSSPATIAL_API bool IsValid() const noexcept;
};
}
