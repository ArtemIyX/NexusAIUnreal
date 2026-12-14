#pragma once

#include "Spatial/SpatialBoundaryKind.h"
#include "Spatial/SpatialPoint.h"
#include <cstdint>

namespace Nexus::Spatial
{
// The walkable side is left of Start-to-End viewed from +Z.
struct FSpatialBoundary
{
	std::uint64_t Id = 0;
	std::uint64_t Polygon = 0;
	FSpatialPoint Start;
	FSpatialPoint End;
	ESpatialBoundaryKind Kind = ESpatialBoundaryKind::Unknown;
};
}
