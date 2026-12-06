#pragma once

#include "Hfsm/HfsmTypes.h"

#include <cstddef>
#include <limits>

namespace Nexus::HFSM
{
struct FHfsmLimits
{
	static constexpr FHfsmId InvalidId = std::numeric_limits<FHfsmId>::max();
	static constexpr std::size_t MaxDepth = 8;
};
}
