#pragma once

#include "Spatial/SpatialQueryLimits.h"
#include <array>
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialQueryServiceNavMember
{
	std::array<std::uint16_t, FSpatialQueryLimits::MaxCandidates> Mapping;
	std::size_t Slot = 0;
	std::size_t Count = 0;
};
}
