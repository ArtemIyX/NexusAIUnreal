#pragma once

#include <cstdint>

namespace Nexus::Beliefs
{
enum class EBeliefTransitionReason : std::uint8_t
{
	Created,
	Evicted,
	FreshVision,
	Aged,
	Merged,
	Retired,
	SearchExhausted
};
}
