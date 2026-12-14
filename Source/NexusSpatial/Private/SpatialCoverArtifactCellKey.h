#pragma once

#include "Spatial/SpatialPoint.h"
#include <cmath>
#include <cstdint>
#include <limits>

namespace Nexus::Spatial
{
[[nodiscard]] inline bool TryMakeSpatialCoverArtifactCellKey(const FSpatialPoint& Point, double Size, std::uint64_t& Out) noexcept
{
	const double X = std::floor(Point.X / Size);
	const double Y = std::floor(Point.Y / Size);
	constexpr double Min = std::numeric_limits<std::int32_t>::min();
	constexpr double Max = std::numeric_limits<std::int32_t>::max();
	if (!(X >= Min && X <= Max && Y >= Min && Y <= Max))
	{
		return false;
	}
	const std::uint32_t KeyX = static_cast<std::uint32_t>(static_cast<std::int32_t>(X));
	const std::uint32_t KeyY = static_cast<std::uint32_t>(static_cast<std::int32_t>(Y));
	Out = (static_cast<std::uint64_t>(KeyX) << 32) | KeyY;
	return true;
}
}
