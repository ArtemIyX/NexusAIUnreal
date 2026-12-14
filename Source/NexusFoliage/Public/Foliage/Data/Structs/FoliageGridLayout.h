#pragma once

#include <cstdint>

namespace Nexus::Foliage
{
struct FFoliageGridLayout
{
	double CellSizeMetres = 2.0;
	std::uint32_t TileSideCells = 32;
};
}
