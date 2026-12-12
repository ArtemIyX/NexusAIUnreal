#pragma once

#include "Spatial/SpatialPoint.h"
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialPathSegment
{
	FSpatialPoint Start;
	FSpatialPoint End;
	std::uint8_t StartArea = 0;
	std::uint8_t EndArea = 0;
};
}
