#pragma once

#include "Spatial/SpatialExposureCoverage.h"

namespace Nexus::Spatial
{
struct FSpatialPathResult
{
	double Cost = 0.0;
	bool bIsReachable = false;
	double Distance = 0.0;
	double IntegratedExposure = 0.0;
	ESpatialExposureCoverage ExposureCoverage = ESpatialExposureCoverage::StaticFallback;

	NEXUSSPATIAL_API void Append(const FSpatialPathResult& Next, double MinFactor) noexcept;
};
}
