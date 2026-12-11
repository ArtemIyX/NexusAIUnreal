#pragma once

#include <cstdint>

namespace Nexus::Foliage
{
struct FFoliageWork
{
	std::uint64_t Cells = 0;
	std::uint64_t Intersections = 0;
	std::uint64_t FieldSamples = 0;
};
}
