#pragma once

#include "Spatial/SpatialPoint.h"
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialNavLocation
{
	FSpatialPoint Position;
	std::uint64_t Polygon = 0;
};
}
