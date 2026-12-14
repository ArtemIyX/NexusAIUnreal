#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
enum class ESpatialStatus : std::uint8_t
{
	Pending,
	Ready,
	Empty,
	Unavailable,
	InvalidInput,
	Capacity,
	AllocationFailure,
	StaleRevision,
	Cancelled,
	Failed,
	SearchBudgetExhausted,
	RayBudgetExhausted,
	UnsupportedVersion,
	Busy,
	Expired,
};
}
