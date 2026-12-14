#pragma once

#include <cstdint>

namespace Nexus::Utility
{
enum class EUtilitySelectionMode : std::uint8_t
{
	Best,
	WeightedTopN,
};
}
