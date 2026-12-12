#include "SpatialWorldTile.h"

namespace Nexus::Spatial
{
void FSpatialWorldTile::Release() noexcept
{
	Key = {};
	Observation = {};
	QueryNavigation.reset();
#if WITH_EDITOR
	PreviewHolders = 0;
	bIsManagedPreview = false;
#endif
	Generation = 0;
	bIsQueued = false;
	bIsRetired = false;
}
}
