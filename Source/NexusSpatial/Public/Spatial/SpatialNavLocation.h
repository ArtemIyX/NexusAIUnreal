#pragma once

#include "Spatial/SpatialPoint.h"
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialNavLocation
{
	FSpatialPoint Position;
	// A revision-scoped convex walkable polygon. Projected locations in it share a continuous walkable surface.
	std::uint64_t Polygon = 0;
};
}
