#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialTerrainGrid
{
	double OriginX = 0.0;
	double OriginY = 0.0;
	double CellSize = 4.0;
	double HorizonRange = 32.0;
	std::uint16_t Width = 0;
	std::uint16_t Height = 0;
};
}
