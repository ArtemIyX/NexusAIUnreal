#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialExposureGrid
{
	double OriginX = 0.0;
	double OriginY = 0.0;
	double CellSize = 4.0;
	std::uint16_t Width = 0;
	std::uint16_t Height = 0;
};
}
