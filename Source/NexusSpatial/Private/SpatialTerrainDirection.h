#pragma once

#include "Spatial/SpatialTerrainLimits.h"
#include <array>

namespace Nexus::Spatial
{
struct FSpatialTerrainDirection
{
	int X;
	int Y;

	// Clockwise in row-major XY coordinates, starting at increasing X.
	static constexpr int Scale = 1024;
	static constexpr int DiagonalComponent = 424;
	[[nodiscard]] static int Offset(int Component, int Step) noexcept;

	static const std::array<FSpatialTerrainDirection, FSpatialTerrainLimits::Directions> All;
};
}
