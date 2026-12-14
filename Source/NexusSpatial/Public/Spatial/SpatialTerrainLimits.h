#pragma once

#include <cstddef>

namespace Nexus::Spatial
{
struct FSpatialTerrainLimits
{
	static constexpr std::size_t MaxAxis = 64;
	static constexpr std::size_t MaxCells = MaxAxis * MaxAxis;
	static constexpr std::size_t MaxTileBytes = 384 * 1024;
	static constexpr std::size_t Directions = 16;
	static constexpr std::size_t MaxHorizonSteps = 16;
	static constexpr double MinCellSize = 0.125;
	static constexpr double MaxCellSize = 64.0;
	static constexpr double MaxHorizonMetres = 256.0;
	static constexpr double MaxCoordinate = 1.0e9;
	static constexpr double MaxHeight = 1.0e6;
};
}
