#pragma once

#include "Spatial/SpatialPoint.h"
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialRayHit
{
	FSpatialPoint Position;
	FSpatialPoint Normal;
	double Distance = 0.0;
	std::uint64_t Obstacle = 0;
	std::uint64_t Material = 0; // Zero means material unavailable.
	bool bIsBlocking = false;
};
}
