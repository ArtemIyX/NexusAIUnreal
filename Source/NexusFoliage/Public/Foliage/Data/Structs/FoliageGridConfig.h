#pragma once

#include <cstddef>
#include <cstdint>

namespace Nexus::Foliage
{
struct FFoliageGridConfig
{
	double CellSizeMetres = 2.0;
	std::uint32_t TileSideCells = 32;
	bool bHasFarCellAverages = false;
	std::size_t MaxTiles = 256;
	std::size_t MaxProfiles = 256;
	std::size_t MaxInstances = 8192;
	std::size_t MaxCells = 65536;
	// Bounds occupied references and conservative AABB enumeration work, including unloaded cells.
	std::size_t MaxReferences = 262144;
	std::size_t MaxMedia = 256;
	std::size_t MaxSnapshotBytes = 32 * 1024 * 1024;
};
}
