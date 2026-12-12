#pragma once

#include "Spatial/SpatialCoverLimits.h"
#include "Spatial/SpatialPoint.h"
#include <array>

namespace Nexus::Spatial
{
class FSpatialDirections
{
	static constexpr double Sin22 = 0.3826834323650898;
	static constexpr double Cos22 = 0.9238795325112867;
	static constexpr double Diagonal = 0.7071067811865476;

public:
	static constexpr std::array<FSpatialPoint, FSpatialCoverLimits::Directions> Planar{{
		{1, 0, 0}, {Cos22, Sin22, 0}, {Diagonal, Diagonal, 0}, {Sin22, Cos22, 0},
		{0, 1, 0}, {-Sin22, Cos22, 0}, {-Diagonal, Diagonal, 0}, {-Cos22, Sin22, 0},
		{-1, 0, 0}, {-Cos22, -Sin22, 0}, {-Diagonal, -Diagonal, 0}, {-Sin22, -Cos22, 0},
		{0, -1, 0}, {Sin22, -Cos22, 0}, {Diagonal, -Diagonal, 0}, {Cos22, -Sin22, 0}}};
};
}
