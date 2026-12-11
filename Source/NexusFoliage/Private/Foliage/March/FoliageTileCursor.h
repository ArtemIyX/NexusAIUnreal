#pragma once

#include <cstdint>

namespace Nexus::Foliage
{
struct FFoliageTile;

struct FFoliageTileCursor
{
	const FFoliageTile* Tile = nullptr;
	std::int64_t FirstX = 0;
	std::int64_t LastX = 0;
	std::int64_t FirstY = 0;
	std::int64_t LastY = 0;
};
}
