#pragma once

#include "Spatial/SpatialTerrainLimits.h"
#include <array>
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialTerrainCell
{
	double Height = 0.0;
	std::array<std::int8_t, FSpatialTerrainLimits::Directions> HorizonDegrees{};
	std::uint16_t HorizonSampled = 0;
	std::uint16_t HorizonComplete = 0;
	std::uint16_t CrestFacing = 0;
	std::uint16_t MilitaryCrestFacing = 0;
	std::uint8_t SlopeDegrees = 0;
	bool bHasHeight = false;
	bool bHasSlope = false;
};
}
