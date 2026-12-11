#pragma once

#include <cstdint>

namespace Nexus::Utility
{
enum class EUtilityProfileStatus : std::uint8_t
{
	Success,
	CountLimit,
	InvalidHeader,
	InvalidLayout,
	InvalidFact,
	InvalidBucket,
	InvalidOption,
	InvalidFallback,
	InvalidGate,
	InvalidConsideration,
	InvalidSelection,
	InvalidBytes,
	AllocationFailure,
};
}
