#pragma once

#include <cstdint>

namespace Nexus::Hearing
{
enum class EHearingStatus : std::uint8_t
{
	Ok,
	Uninitialized,
	InvalidConfig,
	AllocationFailure,
	InvalidInput,
	UnknownCategory,
	StaleCategory,
	OutOfRange,
	MissingTerrain,
	TimeOverflow,
	PairLimit,
	OutputTooSmall,
	OverlappingOutput,
};
}
