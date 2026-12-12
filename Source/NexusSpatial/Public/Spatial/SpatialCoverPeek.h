#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
enum class ESpatialCoverPeek : std::uint8_t
{
	Left = 1 << 0,
	Right = 1 << 1,
	Over = 1 << 2,
};
}
