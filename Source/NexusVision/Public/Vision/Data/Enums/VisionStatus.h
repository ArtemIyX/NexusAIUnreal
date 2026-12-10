#pragma once

#include <cstdint>

namespace Nexus::Vision
{
enum class EVisionStatus : std::uint8_t
{
	Ok,
	NotPrepared,
	InvalidInput,
	CapacityExceeded,
	AllocationFailure,
	AdapterUnavailable,
	Backpressure,
	Pending,
	SequenceExhausted
};
}
