#include "SpatialNativeOverwatchFixture.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
namespace Nexus::Spatial::Tests
{
ESpatialStatus FSpatialNativeOverwatchFixture::BuildTerrain(const FSpatialRevision& Revision, FSpatialTerrainLease& Out)
{
	return FSpatialTerrainTile::Build(Revision, Grid, Heights, Out);
}
}
#endif
