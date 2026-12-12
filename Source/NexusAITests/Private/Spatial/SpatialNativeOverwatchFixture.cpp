#include "SpatialNativeOverwatchFixture.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
namespace Nexus::Spatial::Tests
{
ESpatialStatus FSpatialNativeOverwatchFixture::BuildTerrain(const FSpatialRevision& Revision, FSpatialTerrainLease& Out)
{
	constexpr double CellSize = 1.0;
	constexpr FSpatialTerrainGrid Grid{-5.5, 0.5, CellSize, 3.0, 3, 1};
	constexpr std::array<FSpatialTerrainSample, 3> Input{{
		{RidgeCandidate.Z, true},
		{0.6, true},
		{RidgeCandidate.Z, true}
	}};
	return FSpatialTerrainTile::Build(Revision, Grid, Input, Out);
}
}
#endif
