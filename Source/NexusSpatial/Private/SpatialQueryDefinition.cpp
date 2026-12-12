#include "Spatial/SpatialQueryDefinition.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace Nexus::Spatial
{
bool FSpatialQueryDefinition::IsValid() const noexcept
{
	if (Id == 0 || (Kind != ESpatialQueryKind::FindCover && Kind != ESpatialQueryKind::FindFiringPosition)
		|| !std::isfinite(Radius) || Radius <= 0.0 || Radius > FSpatialQueryLimits::MaxRadius
		|| !std::isfinite(MaxPathCost) || MaxPathCost < 0.0 || MaxPathCost > FSpatialQueryLimits::MaxPathCost
		|| !std::isfinite(MinCoverage) || MinCoverage < 0.0 || MinCoverage > 1.0
		|| CandidateLimit == 0 || CandidateLimit > FSpatialQueryLimits::MaxCandidates
		|| ResultLimit == 0 || ResultLimit > FSpatialQueryLimits::MaxResults || ResultLimit > CandidateLimit
		|| TopK == 0 || TopK > FSpatialQueryLimits::MaxPacketCandidates
		|| RayLimit == 0 || RayLimit > FSpatialQueryLimits::MaxRays
		|| SearchNodeLimit == 0 || SearchNodeLimit > FSpatialLimits::MaxSearchNodes)
	{
		return false;
	}
	const std::array<double, 5> Values{Weights.Coverage, Weights.Protection, Weights.Proximity, Weights.Path, Weights.FiringPose};
	for (double Weight : Values)
	{
		if (!std::isfinite(Weight) || Weight < 0.0 || Weight > 1.0)
		{
			return false;
		}
	}
	return (Kind == ESpatialQueryKind::FindCover
		? Weights.Coverage + Weights.Protection + Weights.Proximity + Weights.Path : Weights.Sum()) > 0.0;
}
}
