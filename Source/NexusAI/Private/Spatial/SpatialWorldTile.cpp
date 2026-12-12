#include "SpatialWorldTile.h"

namespace Nexus::Spatial
{
void FSpatialWorldTile::Release() noexcept
{
	Key = {};
	Observation = {};
	QueryNavigation.reset();
	Generation = 0;
	bIsQueued = false;
	bIsRetired = false;
}
}
