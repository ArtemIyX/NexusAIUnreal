#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
enum class ESpatialQueryKind : std::uint8_t
{
	FindCover,
	FindFiringPosition,
};
}
