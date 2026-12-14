#include "SpatialQueryAssetFixture.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Spatial/NexusSpatialQuery.h"

namespace Nexus::Spatial::Tests
{
void FSpatialQueryAssetFixture::Author(UNexusSpatialQuery& Asset)
{
	Asset.QueryId = 1401;
	Asset.Radius = 20.0;
	Asset.MaxPathCost = 28.0;
	Asset.MinCoverage = -0.0;
	Asset.CoverageWeight = 0.75;
	Asset.ProtectionWeight = 0.5;
	Asset.ProximityWeight = 0.25;
	Asset.PathWeight = 1.0;
	Asset.FiringPoseWeight = 0.5;
	Asset.CandidateLimit = 64;
	Asset.ResultLimit = 2;
	Asset.TopK = 4;
	Asset.RayLimit = 80;
	Asset.SearchNodeLimit = 512;
	Asset.bAllowsNavFallback = true;
}
}
#endif
