#pragma once

#include "Grid/FoliageCellCoord.h"
#include <cstddef>
#include <cstdint>

namespace Nexus::Foliage
{
struct FFoliageCellReference
{
	FFoliageCellCoord Coord{};
	std::uint32_t TileIndex = 0;
	std::size_t InstanceIndex = 0;
};
}
