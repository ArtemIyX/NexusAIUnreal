#pragma once

#include "Spatial/SpatialCoverHeight.h"
#include "Spatial/SpatialCoverKey.h"
#include "Spatial/SpatialNavLocation.h"

namespace Nexus::Spatial
{
struct FSpatialCoverPoint
{
	FSpatialCoverKey Key;
	FSpatialNavLocation Location;
	FSpatialPoint WalkableNormal;
	std::uint64_t Obstacle = 0;
	std::uint64_t Material = 0;
	std::uint16_t CoveredDirections = 0;
	std::uint8_t Peeks = 0;
	std::uint8_t Protection = 0;
	ESpatialCoverHeight Height = ESpatialCoverHeight::Crouched;
};
}
