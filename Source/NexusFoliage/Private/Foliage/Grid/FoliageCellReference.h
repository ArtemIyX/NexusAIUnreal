#pragma once

#include "Grid/FoliageCellCoord.h"
#include <cstddef>

namespace Nexus::Foliage
{
struct FFoliageCellReference
{
	FFoliageCellCoord Coord{};
	std::size_t InstanceIndex = 0;
};
}
