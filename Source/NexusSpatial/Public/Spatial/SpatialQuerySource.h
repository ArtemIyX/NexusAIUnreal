#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
enum class ESpatialQuerySource : std::uint8_t
{
	Cover,
	NavRing,
	TerrainCrest,
};
}
