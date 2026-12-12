#include "SpatialTerrainDirection.h"
#include <cstdlib>

namespace Nexus::Spatial
{
const std::array<FSpatialTerrainDirection, FSpatialTerrainLimits::Directions> FSpatialTerrainDirection::All{{
	{Scale, 0}, {Scale, DiagonalComponent}, {Scale, Scale}, {DiagonalComponent, Scale},
	{0, Scale}, {-DiagonalComponent, Scale}, {-Scale, Scale}, {-Scale, DiagonalComponent},
	{-Scale, 0}, {-Scale, -DiagonalComponent}, {-Scale, -Scale}, {-DiagonalComponent, -Scale},
	{0, -Scale}, {DiagonalComponent, -Scale}, {Scale, -Scale}, {Scale, -DiagonalComponent},
}};

int FSpatialTerrainDirection::Offset(int Component, int Step) noexcept
{
	const int Magnitude = (std::abs(Component) * Step + Scale / 2) / Scale;
	return Component < 0 ? -Magnitude : Magnitude;
}
}
