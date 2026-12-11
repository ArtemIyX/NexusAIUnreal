#pragma once

#include <cstdint>

namespace Nexus::Beliefs
{
enum class EBeliefStatus : std::uint8_t
{
	Ok,
	NotPrepared,
	InvalidSettings,
	InvalidEvidence,
	ClockRewind,
	CapacityExceeded,
	AllocationFailure,
	GenerationExhausted
};
}
