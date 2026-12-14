#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
enum class ESpatialBoundaryKind : std::uint8_t
{
	Unknown,
	Obstacle,
	DropOff,
};
}
