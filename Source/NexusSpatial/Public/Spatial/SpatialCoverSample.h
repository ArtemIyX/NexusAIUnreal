#pragma once

#include "Spatial/SpatialCoverKey.h"
#include "Spatial/SpatialNavLocation.h"
#include <array>

namespace Nexus::Spatial
{
struct FSpatialCoverSample
{
	FSpatialCoverKey Key;
	FSpatialNavLocation Location;
	FSpatialPoint Normal;
	std::array<FSpatialNavLocation, 2> Lateral;
	std::uint8_t LateralMask = 0;
};
}
