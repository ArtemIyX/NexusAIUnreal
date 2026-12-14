#pragma once

#include <cstdint>

namespace Nexus::Perception
{
enum class EBeliefRecastStatus : std::uint8_t
{
	Ready,
	Unknown,
	InvalidInput,
	CapacityExceeded,
	AllocationFailure
};
}
