#pragma once

#include <cstddef>

namespace Nexus::Foliage
{
struct FFoliageSnapshotStats
{
	std::size_t Tiles = 0;
	std::size_t Cells = 0;
	std::size_t Instances = 0;
	std::size_t References = 0;
	std::size_t ReservedBytes = 0;
	std::size_t BuildScratchBytes = 0;
};
}
