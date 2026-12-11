#pragma once

#include "Grid/FoliageCellCoord.h"
#include <cstddef>

namespace Nexus::Foliage
{
struct FFoliageCell
{
	FFoliageCellCoord Coord{};
	std::size_t First = 0;
	std::size_t Count = 0;
	double AverageSigma = 0.0;
};
}
