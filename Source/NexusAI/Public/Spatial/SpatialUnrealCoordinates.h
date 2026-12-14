#pragma once

#include "Spatial/SpatialPoint.h"
#include "EngineDefines.h"
#include <cmath>

namespace Nexus::Spatial
{
class FSpatialUnrealCoordinates
{
public:
	// Use the same stock position bound as world actor checks, before making an Unreal vector.
	static constexpr double CentimetersPerMetre = 100.0;
	static constexpr double MaxMetres = HALF_WORLD_MAX / CentimetersPerMetre;

	[[nodiscard]] static bool Fits(const FSpatialPoint& Position, double Extent = 0.0) noexcept
	{
		if (!Position.IsFinite() || !std::isfinite(Extent) || Extent < 0.0 || Extent > MaxMetres)
		{
			return false;
		}
		const double Limit = MaxMetres - Extent;
		return std::abs(Position.X) <= Limit && std::abs(Position.Y) <= Limit && std::abs(Position.Z) <= Limit;
	}
};
}
