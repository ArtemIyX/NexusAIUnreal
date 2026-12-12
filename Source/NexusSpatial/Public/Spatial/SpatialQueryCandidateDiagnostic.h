#pragma once

#include "Spatial/SpatialExposureCoverage.h"
#include "Spatial/SpatialNavLocation.h"
#include "Spatial/SpatialQueryDisposition.h"
#include "Spatial/SpatialQueryKey.h"

namespace Nexus::Spatial
{
struct FSpatialQueryCandidateDiagnostic
{
	FSpatialQueryKey Key;
	FSpatialNavLocation Location;
	ESpatialQueryDisposition Disposition = ESpatialQueryDisposition::Pending;
	double UpperBound = 0.0;
	double Score = 0.0;
	double PathCost = 0.0;
	double PathDistance = 0.0;
	double PathExposure = 0.0;
	ESpatialExposureCoverage PathExposureCoverage = ESpatialExposureCoverage::StaticFallback;
};
}
