#pragma once

#include "Grid/FoliageCellCoord.h"
#include <cstddef>

namespace Nexus::Foliage
{
struct FFoliageTileCellRange
{
	std::size_t First = 0;
	std::size_t Count = 0;
	std::size_t DirectFirst = 0;
	FFoliageCellCoord DirectMin{};
	FFoliageCellCoord DirectSize{};
};
}
